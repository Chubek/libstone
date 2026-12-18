#pragma once
#include "Binder.hpp"

namespace firestone::front {
inline std::map<Id, std::vector<Id>> references(const Program &p) {
    std::map<Id, std::vector<Id>> result;
    for (Id i = 0; i < p.nodes.size(); ++i)
        if (p[i].target != none)
            result[p[i].target].push_back(i);
    return result;
}
} // namespace firestone::front
