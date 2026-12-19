#pragma once
#include "Common.hpp"

namespace firestone::front {
struct DAG {
    struct Vertex {
        std::string kind, text;
        Span span;
        Tags tags;
        std::vector<Id> children;
        bool operator<(const Vertex &v) const {
            return std::tie(kind, text, span, tags, children) <
                   std::tie(v.kind, v.text, v.span, v.tags, v.children);
        }
    };
    std::vector<Vertex> nodes;
    Id root = none;
};
inline DAG to_dag(const Node &root, Limits limits = {}) {
    DAG dag;
    std::map<DAG::Vertex, Id> intern;
    detail::Budget b{limits};
    struct Frame {
        const Node *node;
        Id next;
        DAG::Vertex vertex;
    };
    std::vector<Frame> stack;
    auto enter = [&](const Node &n) {
        b.visit(stack.size());
        stack.push_back({&n, 0, {n.kind, n.text, n.span, n.tags, {}}});
    };
    enter(root);
    while (!stack.empty()) {
        auto &frame = stack.back();
        if (frame.next < frame.node->children.size()) {
            const Node &child = frame.node->children[frame.next++];
            enter(child);
            continue;
        }
        auto result = intern.emplace(frame.vertex, dag.nodes.size());
        if (result.second)
            dag.nodes.push_back(std::move(frame.vertex));
        Id id = result.first->second;
        stack.pop_back();
        if (stack.empty())
            dag.root = id;
        else
            stack.back().vertex.children.push_back(id);
    }
    return dag;
}
} // namespace firestone::front
