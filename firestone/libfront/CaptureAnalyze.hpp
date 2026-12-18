#pragma once
#include "Binder.hpp"

namespace firestone::front {
inline Graph captures(const Program &p) {
    Graph result;
    for (auto &n : p.nodes) {
        if (n.target == none || p[n.target].kind == "fn" || p[n.target].owner == none)
            continue;
        for (Id fn = n.owner; fn != none && fn != p[n.target].owner; fn = p[fn].owner)
            result[fn].insert(n.target);
    }
    return result;
}
} // namespace firestone::front
