#pragma once
#include "CallgraphBuilder.hpp"

namespace firestone::front {
using Effects = std::map<Id, std::set<std::string>>;
inline Effects effects(const Program &p,
                       const std::map<std::string, std::string> &kinds = {
                           {"print", "io"}, {"assign", "write"}, {"box", "alloc"}, {"load", "read"}}) {
    Effects result;
    Graph callers;
    std::vector<Id> queue;
    for (auto &n : p.nodes) {
        auto it = kinds.find(n.kind);
        if (it != kinds.end() && result[n.owner].insert(it->second).second)
            queue.push_back(n.owner);
    }
    for (auto &edge : callgraph(p))
        for (Id callee : edge.second)
            callers[callee].insert(edge.first);
    while (!queue.empty()) {
        Id fn = queue.back();
        queue.pop_back();
        for (Id caller : callers[fn]) {
            auto &dst = result[caller];
            auto before = dst.size();
            dst.insert(result[fn].begin(), result[fn].end());
            if (before != dst.size())
                queue.push_back(caller);
        }
    }
    return result;
}
} // namespace firestone::front
