#pragma once
#include "HeapGraphBuilder.hpp"

namespace firestone::front {
inline std::set<Id> escaping(const Program &p) {
    auto g = heap_graph(p);
    std::vector<Id> queue;
    std::set<Id> result;
    for (Id i = 0; i < p.nodes.size(); ++i) {
        auto &n = p[i];
        if (n.kind == "fn" || (n.kind == "let" && n.owner == none))
            queue.push_back(i);
        if (n.kind == "call")
            queue.insert(queue.end(), n.children.begin(), n.children.end());
        if (n.kind == "assign" && n.target != none && p[n.target].owner != n.owner)
            queue.push_back(n.target);
    }
    while (!queue.empty()) {
        Id i = queue.back();
        queue.pop_back();
        if (result.insert(i).second)
            for (Id j : g[i])
                queue.push_back(j);
    }
    return result;
}
} // namespace firestone::front
