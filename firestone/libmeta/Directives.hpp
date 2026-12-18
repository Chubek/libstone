#pragma once

#include "EDef.hpp"
#include "XDef.hpp"

#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace firestone::meta {

struct Define {
    std::string name;
    Macro macro;
    Stage stage = 0;

    void apply(ExpansionManager& current) const {
        current.define(name, macro, stage);
    }
};

struct Undefine {
    std::string name;
    Stage stage = 0;

    bool apply(ExpansionManager& current) const {
        return current.undefine(name, stage);
    }
};

using Directive = std::variant<Define, Undefine, XDef, EDef>;
using DirectiveItem = std::variant<Syntax, Directive>;

// The caller supplies the current and root environments. Pass the same
// manager for both at the root. Distinct managers keep separate bindings;
// passing a root here does not add a fallback lookup to the current manager.
inline void apply_directive(const Directive& directive, ExpansionManager& current,
                            ExpansionManager& root, ExpansionLimits limits = {}) {
    std::visit([&](const auto& operation) {
        using Operation = std::decay_t<decltype(operation)>;
        if constexpr (std::is_same_v<Operation, XDef>) {
            operation.apply(current, root, limits);
        } else if constexpr (std::is_same_v<Operation, EDef>) {
            operation.apply(current, limits);
        } else {
            operation.apply(current);
        }
    }, directive);
}

inline void apply_directive(const Directive& directive, ExpansionManager& root,
                            ExpansionLimits limits = {}) {
    apply_directive(directive, root, root, limits);
}

// Process code and directives in source order. The stage argument is for code;
// directives carry their own stages. Only code contributes to the result.
// Limits apply per expansion. Earlier directives remain applied if a later
// item fails.
inline SyntaxList expand_directives(const std::vector<DirectiveItem>& items,
                                    ExpansionManager& current, ExpansionManager& root,
                                    Stage stage = 0, ExpansionLimits limits = {}) {
    SyntaxList output;
    for (const auto& item : items) {
        if (const auto* code = std::get_if<Syntax>(&item)) {
            output.push_back(current.expand(*code, stage, limits));
        } else {
            apply_directive(std::get<Directive>(item), current, root, limits);
        }
    }
    return output;
}

inline SyntaxList expand_directives(const std::vector<DirectiveItem>& items,
                                    ExpansionManager& root, Stage stage = 0,
                                    ExpansionLimits limits = {}) {
    return expand_directives(items, root, root, stage, limits);
}

} // namespace firestone::meta
