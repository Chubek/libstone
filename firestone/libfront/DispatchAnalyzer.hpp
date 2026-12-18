#pragma once
#include "OverloadResolver.hpp"

namespace firestone::front {
// Resolve each admissible concrete argument tuple. A singleton set permits direct dispatch.
inline std::set<Id> dispatch_targets(const std::vector<Signature> &choices, const std::string &name,
                                     const std::vector<std::vector<Type>> &cases) {
    std::set<Id> result;
    for (auto &args : cases)
        result.insert(resolve_overload(choices, name, args).index);
    return result;
}
} // namespace firestone::front
