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
    auto build = [&](auto &self, const Node &n, Id depth) -> Id {
        b.visit(depth);
        DAG::Vertex v{n.kind, n.text, n.span, n.tags, {}};
        for (auto &c : n.children)
            v.children.push_back(self(self, c, depth + 1));
        auto result = intern.emplace(v, dag.nodes.size());
        if (result.second)
            dag.nodes.push_back(std::move(v));
        return result.first->second;
    };
    dag.root = build(build, root, 0);
    return dag;
}
} // namespace firestone::front
