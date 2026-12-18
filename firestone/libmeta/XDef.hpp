#pragma once

#include "EDef.hpp"

#include <string>

namespace firestone::meta {

// Like EDef, XDef expands its body using the current environment. It installs
// the resulting replacement in the caller-supplied root environment.
struct XDef {
    std::string name;
    Syntax body;
    Stage stage = 0;

    void apply(const ExpansionManager& current, ExpansionManager& root,
               ExpansionLimits limits = {}) const {
        detail::define_expanded(name, body, stage, current, root, limits);
    }

    void apply(ExpansionManager& root, ExpansionLimits limits = {}) const {
        apply(root, root, limits);
    }
};

} // namespace firestone::meta
