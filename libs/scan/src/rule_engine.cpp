#include "euxis/scan/rule_engine.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace euxis::scan {

namespace {

/// Match context threaded through recursive evaluation. Carries
/// just enough graph/ast state for the new Inside pattern kind
/// to walk the AstChild parent chain. Literal / Composite /
/// Alternation / Negation only consume `text`; only Inside reaches
/// for the rest.
struct MatchContext {
    const euxis::cpg::Graph& graph;
    const euxis::parse::Ast& ast;
    euxis::cpg::NodeId current_node;
};

bool pattern_matches(const Pattern& p,
                     std::string_view text,
                     const MatchContext& ctx);

/// Inside semantics: the pattern matches when ANY AstChild
/// ancestor of `current_node` (excluding `current_node` itself)
/// has source text that satisfies the nested child pattern.
/// Bottom-up walk; bails the first time a child pattern matches.
bool inside_matches(const Pattern& inside,
                    const MatchContext& ctx) {
    if (inside.children.empty()) return false;
    const auto& child = inside.children.front();
    auto parent = ctx.graph.parent(ctx.current_node);
    while (parent.is_valid()) {
        const auto* parent_node = ctx.graph.get(parent);
        if (parent_node != nullptr) {
            auto parent_text = ctx.ast.node_text(parent_node->range);
            if (!parent_text.empty()) {
                MatchContext climbed{ctx.graph, ctx.ast, parent};
                if (pattern_matches(child, parent_text, climbed)) return true;
            }
        }
        parent = ctx.graph.parent(parent);
    }
    return false;
}

/// Recursive pattern evaluator.
///  - Literal     : straight substring search on `text`.
///  - Composite   : AND of children.
///  - Alternation : OR of children.
///  - Negation    : NOT of the (single) child.
///  - Inside      : child must match the text of an AstChild
///                  ancestor of `current_node`.
bool pattern_matches(const Pattern& p,
                     std::string_view text,
                     const MatchContext& ctx) {
    switch (p.kind) {
        case PatternKind::Literal:
            if (p.text.empty()) return false;
            return text.find(p.text) != std::string_view::npos;
        case PatternKind::Composite:
            if (p.children.empty()) return false;
            return std::all_of(p.children.begin(), p.children.end(),
                [&](const Pattern& c) { return pattern_matches(c, text, ctx); });
        case PatternKind::Alternation:
            if (p.children.empty()) return false;
            return std::any_of(p.children.begin(), p.children.end(),
                [&](const Pattern& c) { return pattern_matches(c, text, ctx); });
        case PatternKind::Negation:
            if (p.children.empty()) return true;  // vacuous-not = true
            return !pattern_matches(p.children.front(), text, ctx);
        case PatternKind::Inside:
            return inside_matches(p, ctx);
    }
    return false;
}

bool rule_matches_language(const Rule& r, euxis::parse::Language lang) {
    if (r.languages.empty()) return true;  // unconstrained
    return std::find(r.languages.begin(), r.languages.end(), lang) !=
           r.languages.end();
}

auto fnv1a(std::initializer_list<std::string_view> parts) -> std::uint64_t {
    std::uint64_t h = 0xcbf29ce484222325ULL;
    for (const auto part : parts) {
        for (const unsigned char ch : part) {
            h ^= ch;
            h *= 0x100000001b3ULL;
        }
        h ^= 0xff;  // separator: ("ab","c") and ("a","bc") differ
        h *= 0x100000001b3ULL;
    }
    return h;
}

auto hex128(std::uint64_t h) -> std::string {
    static constexpr std::array<char, 16> hex{'0', '1', '2', '3', '4', '5', '6', '7',
                                              '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};
    std::string out;
    out.reserve(32);
    for (const std::uint64_t v : {h, std::uint64_t{h ^ 0x5a5a5a5a5a5a5a5aULL}})
        for (int i = 15; i >= 0; --i)
            out.push_back(hex[(v >> (i * 4)) & 0xF]);
    return out;
}

// "./src//a.js" and "src/a.js" are the same file.
auto normalised_path(const std::string& file) -> std::string {
    auto path = std::filesystem::path{file}.lexically_normal().generic_string();
    return path.starts_with("./") ? path.substr(2) : path;
}

// Runs of whitespace collapse to one space, so reindenting keeps identity.
auto normalised_snippet(std::string_view text) -> std::string {
    std::string out;
    for (const char c : text) {
        const bool space = c == ' ' || c == '\t' || c == '\n' || c == '\r';
        if (!space)
            out.push_back(c);
        else if (!out.empty() && out.back() != ' ')
            out.push_back(' ');
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    return out;
}

// The name of the nearest named ancestor (function, class), or "".
auto enclosing_symbol(const euxis::cpg::Graph& graph, euxis::cpg::NodeId id) -> std::string_view {
    for (auto parent = graph.parent(id); parent.is_valid(); parent = graph.parent(parent)) {
        const auto* node = graph.get(parent);
        if (node != nullptr && !node->name.empty())
            return node->name;
    }
    return {};
}

auto make_finding(const Rule& r,
                  const RulePack& pack,
                  const euxis::cpg::Node& node,
                  const std::string& file) -> euxis::security::Finding {
    using namespace euxis::security;
    Finding f;
    std::ostringstream rule_id;
    rule_id << "opengrep/" << pack.name << "/" << r.id;
    f.rule_id    = rule_id.str();
    f.message    = r.message;
    f.severity   = to_security_severity(r.severity);
    f.confidence = Confidence::Probable;
    f.source     = RuleSource::OpenGrep;

    SourceLocation loc;
    loc.path         = file;
    loc.start_line   = static_cast<int>(node.range.start_row + 1);
    loc.start_column = static_cast<int>(node.range.start_column + 1);
    loc.end_line     = static_cast<int>(node.range.end_row + 1);
    loc.end_column   = static_cast<int>(node.range.end_column + 1);
    f.primary_location = loc;

    if (r.metadata.primary_cwe) {
        f.cwe = CweRef{
            .id         = *r.metadata.primary_cwe,
            .short_name = "",
            .in_top_25_2025 = false,
            .top_25_rank    = 0,
        };
    }
    if (r.metadata.primary_owasp) {
        f.owasp = *r.metadata.primary_owasp;
    }
    f.compliance_taxa = r.metadata.references;
    return f;
}

// The nodes that match `rule` and have no child that also matches: a
// match fires once, on the deepest node holding it, not again on each
// enclosing expression, statement, function and file.
auto deepest_matches(const Rule& rule, const euxis::parse::Ast& ast, const euxis::cpg::Graph& graph)
    -> std::vector<const euxis::cpg::Node*> {
    std::vector<const euxis::cpg::Node*> matched;
    std::unordered_set<std::uint32_t> has_matching_child;
    for (const auto& node : graph.nodes()) {
        const auto text = ast.node_text(node.range);
        if (text.empty() || !pattern_matches(rule.pattern, text, MatchContext{graph, ast, node.id}))
            continue;
        matched.push_back(&node);
        has_matching_child.insert(graph.parent(node.id).value);
    }
    std::erase_if(matched, [&](const auto* n) { return has_matching_child.contains(n->id.value); });
    return matched;
}

} // namespace

auto apply_rules(const RulePack& pack,
                 const euxis::parse::Ast& ast,
                 const euxis::cpg::Graph& graph,
                 const std::string& file) -> EngineResult {
    EngineResult result;
    auto& stats = result.stats;
    stats.rules_evaluated = pack.rules.size();
    const auto path = normalised_path(file);
    std::unordered_map<std::string, int> repeats;  // identical keys in this file

    for (const auto& rule : pack.rules) {
        if (!rule_matches_language(rule, ast.language())) {
            ++stats.skipped_language_mismatch;
            continue;
        }
        stats.nodes_visited += graph.nodes().size();
        for (const auto* node : deepest_matches(rule, ast, graph)) {
            auto finding = make_finding(rule, pack, *node, file);
            const auto snippet = normalised_snippet(ast.node_text(node->range));
            const auto symbol = enclosing_symbol(graph, node->id);
            const auto key = finding.rule_id + '\0' + std::string{symbol} + '\0' + snippet;
            const auto ordinal = std::to_string(repeats[key]++);
            finding.stable_fingerprint =
                hex128(fnv1a({finding.rule_id, path, symbol, snippet, ordinal}));
            result.findings.push_back(std::move(finding));
            ++stats.findings_emitted;
        }
    }
    return result;
}

} // namespace euxis::scan
