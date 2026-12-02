#include "euxis/cpg/graph.hpp"

#include <algorithm>
#include <cassert>

namespace euxis::cpg {

namespace {

/// Element for 1-based `id` in a per-node index, growing it on demand.
template <typename T>
auto slot_for(std::vector<T>& index, NodeId id) -> T& {
    const auto idx = std::size_t{id.value} - 1U;
    if (index.size() <= idx)
        index.resize(idx + 1U);
    return index[idx];
}

}  // namespace

Graph::Graph() = default;

auto Graph::node_count() const noexcept -> std::size_t {
    return nodes_.size();
}

auto Graph::edge_count() const noexcept -> std::size_t {
    return edges_.size();
}

auto Graph::nodes() const noexcept -> std::span<const Node> {
    return std::span<const Node>{nodes_.data(), nodes_.size()};
}

auto Graph::edges() const noexcept -> std::span<const Edge> {
    return std::span<const Edge>{edges_.data(), edges_.size()};
}

auto Graph::get(NodeId id) const noexcept -> const Node* {
    if (!id.is_valid()) return nullptr;
    std::size_t idx = id.value - 1U;  // ids are 1-based; index 0 = id 1
    if (idx >= nodes_.size()) return nullptr;
    return &nodes_[idx];
}

auto Graph::root() const noexcept -> NodeId { return root_; }

auto Graph::add_node(Node n) -> NodeId {
    NodeId id{static_cast<std::uint32_t>(nodes_.size() + 1)};
    n.id = id;
    nodes_.push_back(std::move(n));
    if (!root_.is_valid()) {
        root_ = id;
    }
    return id;
}

void Graph::add_edge(Edge e) {
    assert(e.source.is_valid() && "Graph::add_edge — source must be valid");
    assert(e.target.is_valid() && "Graph::add_edge — target must be valid");
    edges_.push_back(e);
    // Asserts vanish under NDEBUG: never index an invalid id.
    if (e.source.is_valid() && e.target.is_valid())
        index_edge(edges_.size() - 1U);
}

void Graph::index_edge(std::size_t edge_idx) {
    const auto& e = edges_[edge_idx];
    auto& out = slot_for(out_edges_, e.source);
    out.push_back(static_cast<std::uint32_t>(edge_idx));
    if (e.kind != EdgeKind::AstChild)
        return;
    // First AstChild edge wins, as the linear scan it replaced did.
    auto& parent = slot_for(ast_parent_, e.target);
    if (!parent.is_valid())
        parent = e.source;
}

auto Graph::find_by_kind(NodeKind kind) const -> std::vector<NodeId> {
    std::vector<NodeId> out;
    out.reserve(8);
    for (const auto& n : nodes_) {
        if (n.kind == kind) out.push_back(n.id);
    }
    return out;
}

auto Graph::find_if(const std::function<bool(const Node&)>& pred) const
    -> std::vector<NodeId> {
    std::vector<NodeId> out;
    if (!pred) return out;
    out.reserve(8);
    for (const auto& n : nodes_) {
        if (pred(n)) out.push_back(n.id);
    }
    return out;
}

auto Graph::children(NodeId parent_id) const -> std::vector<NodeId> {
    return successors(parent_id, EdgeKind::AstChild);
}

auto Graph::successors(NodeId source, EdgeKind kind) const -> std::vector<NodeId> {
    std::vector<NodeId> out;
    if (!source.is_valid())
        return out;
    const auto idx = std::size_t{source.value} - 1U;
    if (idx >= out_edges_.size())
        return out;
    for (const auto edge_idx : out_edges_[idx]) {
        const auto& e = edges_[edge_idx];
        if (e.kind == kind)
            out.push_back(e.target);
    }
    return out;
}

auto Graph::parent(NodeId child) const noexcept -> NodeId {
    if (!child.is_valid()) return kNullNode;
    const auto idx = std::size_t{child.value} - 1U;
    if (idx >= ast_parent_.size())
        return kNullNode;
    return ast_parent_[idx];
}

auto Graph::descendant_count(NodeId root_id) const -> std::size_t {
    if (!root_id.is_valid()) return 0;
    std::size_t total = 1;  // include `root_id` itself
    // Frontier DFS keeps recursion bounded; each node costs its
    // out-degree via the adjacency index.
    std::vector<NodeId> frontier{root_id};
    while (!frontier.empty()) {
        NodeId current = frontier.back();
        frontier.pop_back();
        for (NodeId child : children(current)) {
            total += 1;
            frontier.push_back(child);
        }
    }
    return total;
}

auto enclosing_symbol(const Graph& graph, NodeId id) -> std::string_view {
    for (auto parent = graph.parent(id); parent.is_valid(); parent = graph.parent(parent)) {
        const auto* node = graph.get(parent);
        if (node != nullptr && !node->name.empty())
            return node->name;
    }
    return {};
}

} // namespace euxis::cpg
