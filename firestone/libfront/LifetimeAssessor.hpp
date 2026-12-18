#pragma once
#include "EscapeAnalyzer.hpp"

namespace firestone::front {
struct Lifetime {
    Id first, last;
    bool escapes;
};
inline std::map<Id, Lifetime> lifetimes(const Program &p) {
    auto live = escaping(p);
    std::map<Id, Lifetime> result;
    for (Id i = 0; i < p.nodes.size(); ++i) {
        auto &n = p[i];
        if (n.kind == "let" || n.kind == "param" || n.kind == "box")
            result.emplace(i, Lifetime{i, i, live.count(i) != 0});
        if (result.count(n.target))
            result.at(n.target).last = i;
    }
    return result;
}
inline Diagnostics check_borrows(const Program &p) {
    Diagnostics errors;
    auto sinks = escaping(p);
    auto sources = heap_graph(p);
    // A reference can also outlive an inner block without leaving the function.
    Graph consumers;
    for (auto &edge : sources)
        for (Id source : edge.second)
            consumers[source].insert(edge.first);
    for (Id id = 0; id < p.nodes.size(); ++id) {
        auto &n = p[id];
        if (n.kind != "borrow")
            continue;
        auto &value = p[n.children.at(0)];
        if (value.target == none)
            continue;
        Id scope = p[value.target].parent;
        while (scope != none && p[scope].kind == "seq")
            scope = p[scope].parent;
        if (scope == none || p[scope].kind == "module")
            continue;
        bool escapes = sinks.count(id);
        std::set<Id> seen;
        std::vector<Id> pending{id};
        while (!escapes && !pending.empty()) {
            Id use = pending.back();
            pending.pop_back();
            if (use < scope || use >= p[scope].end)
                escapes = true;
            else if (seen.insert(use).second)
                for (Id other : consumers[use])
                    pending.push_back(other);
        }
        if (escapes)
            errors.push_back({n.span, "borrow may outlive local storage"});
    }
    return errors;
}
} // namespace firestone::front
