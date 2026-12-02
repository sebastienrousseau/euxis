#include "euxis/taint/analyzer.hpp"

#include <array>
#include <cstdint>
#include <queue>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace euxis::taint {

namespace {

using euxis::cpg::EdgeKind;
using euxis::cpg::Graph;
using euxis::cpg::Node;
using euxis::cpg::NodeId;
using euxis::cpg::kNullNode;

/// Classify a node against the spec lists. Each node carries at
/// most one role; sanitizers take precedence over sinks which take
/// precedence over sources. This matches the semantics callers
/// expect — a function that both reads and quotes input is a
/// sanitizer, not a source.
enum class Role : std::uint8_t { None, Source, Sink, Sanitizer };

struct ClassificationEntry {
    Role role{Role::None};
    std::size_t spec_index{0};  ///< Index into the matching spec list
};

bool matches(const std::string& pattern, std::string_view text) noexcept {
    if (pattern.empty() || text.empty()) return false;
    return text.find(pattern) != std::string_view::npos;
}

std::vector<ClassificationEntry> classify_all(
    const Graph& graph,
    const euxis::parse::Ast& ast,
    const TaintSpec& spec,
    AnalysisStats& stats) {

    std::vector<ClassificationEntry> roles(graph.node_count() + 1U);
    const auto language = ast.language();

    for (const auto& node : graph.nodes()) {
        auto text = ast.node_text(node.range);
        if (text.empty()) continue;

        // Sanitizer wins.
        for (std::size_t i = 0; i < spec.sanitizers.size(); ++i) {
            const auto& s = spec.sanitizers[i];
            if (!applies_to(s.languages, language)) continue;
            if (!matches(s.pattern, text)) continue;
            roles[node.id.value] = {Role::Sanitizer, i};
            ++stats.sanitizers_matched;
            goto next_node;
        }
        // Sinks next.
        for (std::size_t i = 0; i < spec.sinks.size(); ++i) {
            const auto& s = spec.sinks[i];
            if (!applies_to(s.languages, language)) continue;
            if (!matches(s.pattern, text)) continue;
            roles[node.id.value] = {Role::Sink, i};
            ++stats.sinks_matched;
            goto next_node;
        }
        // Sources last.
        for (std::size_t i = 0; i < spec.sources.size(); ++i) {
            const auto& s = spec.sources[i];
            if (!applies_to(s.languages, language)) continue;
            if (!matches(s.pattern, text)) continue;
            roles[node.id.value] = {Role::Source, i};
            ++stats.sources_matched;
            break;
        }
        next_node:;
    }
    return roles;
}

/// BFS forward along Ddg edges from `source`. For every reached
/// node that is a sink (and not preceded by a sanitizer), record
/// a flow. Sanitizers terminate propagation through their node.
void bfs_from_source(
    const Graph& graph,
    NodeId source,
    const std::vector<ClassificationEntry>& roles,
    const TaintSpec& spec,
    std::vector<TaintFlow>& flows,
    AnalysisStats& stats) {

    std::unordered_set<std::uint32_t> visited;
    visited.insert(source.value);

    // Each frontier entry remembers the path so the emitted flow
    // carries the full chain. Memory cost is O(path length × outdegree)
    // which is fine for file-scale graphs.
    std::queue<std::vector<NodeId>> frontier;
    frontier.push({source});

    while (!frontier.empty()) {
        auto path = std::move(frontier.front());
        frontier.pop();
        NodeId current = path.back();
        ++stats.bfs_nodes_visited;

        // Reached a sink — emit a flow. Direct sink-tagged node
        // wins; otherwise walk the AstChild parent chain looking
        // for a sink-tagged ancestor (e.g. an Identifier use of
        // a tainted variable inside a `call` node where the call
        // itself is the sink-matched site).
        NodeId sink_match = kNullNode;
        if (current != source && roles[current.value].role == Role::Sink) {
            sink_match = current;
        } else if (current != source) {
            for (NodeId anc = graph.parent(current);
                 anc.is_valid();
                 anc = graph.parent(anc)) {
                if (roles[anc.value].role == Role::Sink) {
                    sink_match = anc;
                    break;
                }
                if (roles[anc.value].role == Role::Sanitizer) break;
            }
        }
        if (sink_match.is_valid()) {
            const auto& sink_spec = spec.sinks[roles[sink_match.value].spec_index];
            const auto& source_spec =
                spec.sources[roles[source.value].spec_index];
            auto emitted_path = path;
            if (emitted_path.back() != sink_match) {
                emitted_path.push_back(sink_match);
            }
            flows.push_back(TaintFlow{
                .source_node    = source,
                .sink_node      = sink_match,
                .path           = std::move(emitted_path),
                .source_spec_id = source_spec.id,
                .sink_spec_id   = sink_spec.id,
            });
            ++stats.flows_emitted;
            // Don't expand past the sink — once we've found this
            // sink the path through it is reported; deeper sinks
            // along the same chain are still reachable via other
            // frontier branches.
            continue;
        }

        // Sanitizer terminates propagation past this node.
        if (current != source && roles[current.value].role == Role::Sanitizer) {
            continue;
        }

        // Expand along Ddg edges. Iterating graph.edges() is O(E)
        // per pop, giving O(V·E) overall — fine for the per-file
        // graphs euxis scans.
        for (const auto& e : graph.edges()) {
            if (e.kind != EdgeKind::Ddg) continue;
            if (e.source != current) continue;
            if (visited.find(e.target.value) != visited.end()) continue;
            visited.insert(e.target.value);
            auto extended = path;
            extended.push_back(e.target);
            frontier.push(std::move(extended));
        }
    }
}

auto location_of(const Node& node, const std::string& file) -> euxis::security::SourceLocation {
    euxis::security::SourceLocation loc;
    loc.path = file;
    loc.start_line = static_cast<int>(node.range.start_row + 1);
    loc.start_column = static_cast<int>(node.range.start_column + 1);
    loc.end_line = static_cast<int>(node.range.end_row + 1);
    loc.end_column = static_cast<int>(node.range.end_column + 1);
    return loc;
}

// Content, not position: the rule (which names the source and sink
// specs), the path, the enclosing symbol, both nodes' names, and an
// ordinal for identical repeats in the file.
auto taint_fingerprint(const std::string& rule_id, const std::string& path,
                       const euxis::cpg::Graph& graph, const Node& source, const Node& sink,
                       std::unordered_map<std::string, int>& repeats) -> std::string {
    const auto symbol = euxis::cpg::enclosing_symbol(graph, sink.id);
    const auto key = rule_id + '\0' + std::string{symbol} + '\0' + source.name + '\0' + sink.name;
    return euxis::security::fingerprint_of(
        {rule_id, path, symbol, source.name, sink.name, std::to_string(repeats[key]++)});
}

} // namespace

auto analyze(const euxis::cpg::Graph& graph,
             const euxis::parse::Ast& ast,
             const TaintSpec& spec) -> AnalysisResult {
    AnalysisResult result;
    if (graph.node_count() == 0) return result;

    auto roles = classify_all(graph, ast, spec, result.stats);

    for (const auto& node : graph.nodes()) {
        if (roles[node.id.value].role != Role::Source) continue;
        bfs_from_source(graph, node.id, roles, spec,
                        result.flows, result.stats);
    }
    return result;
}

auto flows_to_findings(const AnalysisResult& result,
                       const euxis::cpg::Graph& graph,
                       const std::string& file_path)
    -> std::vector<euxis::security::Finding> {
    std::vector<euxis::security::Finding> out;
    out.reserve(result.flows.size());
    const auto path = euxis::security::normalised_path(file_path);
    std::unordered_map<std::string, int> repeats;  // identical keys in this file

    for (const auto& flow : result.flows) {
        const Node* sink_node   = graph.get(flow.sink_node);
        const Node* source_node = graph.get(flow.source_node);
        if (sink_node == nullptr || source_node == nullptr) continue;

        euxis::security::Finding f;
        std::ostringstream rule_id;
        rule_id << "euxis-taint/" << flow.source_spec_id
                << "->" << flow.sink_spec_id;
        f.rule_id = rule_id.str();

        std::ostringstream msg;
        msg << "Tainted data from " << flow.source_spec_id
            << " reaches " << flow.sink_spec_id
            << " without sanitisation.";
        f.message = msg.str();

        f.severity   = euxis::security::Severity::High;
        f.confidence = euxis::security::Confidence::Probable;
        f.source = euxis::security::RuleSource::EuxisCore;  // deterministic, first-party

        f.primary_location = location_of(*sink_node, file_path);
        f.related_locations.push_back(location_of(*source_node, file_path));
        for (std::size_t i = 1; i + 1 < flow.path.size(); ++i) {
            if (const Node* hop = graph.get(flow.path[i]))
                f.related_locations.push_back(location_of(*hop, file_path));
        }
        f.stable_fingerprint =
            taint_fingerprint(f.rule_id, path, graph, *source_node, *sink_node, repeats);

        out.push_back(std::move(f));
    }
    return out;
}

} // namespace euxis::taint
