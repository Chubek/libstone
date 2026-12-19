#pragma once
#include "Binder.hpp"

namespace firestone::front {
inline Graph callgraph(const Program &p) {
    Graph result;
    for (Id id = 0; id < p.nodes.size(); ++id) {
        auto &n = p[id];
        if (n.kind == "fn")
            result.try_emplace(id);
        // The sentinel owner denotes module-level code; other owners must be functions.
        if (n.kind == "call" && n.target != none && p[n.target].kind == "fn" &&
            (n.owner == none || p[n.owner].kind == "fn"))
            result[n.owner].insert(n.target);
    }
    return result;
}
} // namespace firestone::front
