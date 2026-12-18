#pragma once

#include "ExpansionManager.hpp"

#include <vector>

namespace firestone::meta {

// Each stage receives the result of the preceding stage and its own expansion
// budget. Stages run in the supplied order, including repeated stages.
inline Syntax expand_stages(const ExpansionManager& manager, const Syntax& syntax,
                            const std::vector<Stage>& stages,
                            ExpansionLimits limits = {}) {
    auto stage = stages.begin();
    if (stage == stages.end()) return syntax;
    Syntax result = manager.expand(syntax, *stage, limits);
    for (++stage; stage != stages.end(); ++stage) {
        result = manager.expand(result, *stage, limits);
    }
    return result;
}

} // namespace firestone::meta
