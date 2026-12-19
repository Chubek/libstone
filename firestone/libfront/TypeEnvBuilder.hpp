#pragma once
#include "Binder.hpp"
#include "KindChecker.hpp"

namespace firestone::front {
using TypeEnv = std::vector<Type>;
inline TypeEnv type_env(const Program &p) {
    TypeEnv types;
    types.reserve(p.nodes.size());
    for (Id id = 0; id < p.nodes.size(); ++id)
        types.push_back({"?" + std::to_string(id)});
    return types;
}
} // namespace firestone::front
