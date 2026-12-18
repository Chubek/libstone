#pragma once

#include "ExpansionManager.hpp"

#include <stdexcept>
#include <string>
#include <utility>

namespace firestone::meta {

namespace detail {

inline void define_expanded(const std::string& name, const Syntax& body, Stage stage,
                            const ExpansionManager& source, ExpansionManager& destination,
                            ExpansionLimits limits) {
    if (name.empty()) throw std::invalid_argument("empty macro name");
    auto expanded = source.expand(body, stage, limits);
    destination.define(name, [replacement = std::move(expanded)](const Syntax&, ExpansionContext&) {
        return replacement;
    }, stage);
}

} // namespace detail

// An EDef expands its body once at definition time, at the binding's stage,
// using the bindings already visible in the current environment. It installs
// the resulting syntax as a constant replacement; invocation arguments are
// ignored and replacement syntax is still subject to ordinary expansion.
struct EDef {
    std::string name;
    Syntax body;
    Stage stage = 0;

    void apply(ExpansionManager& current, ExpansionLimits limits = {}) const {
        detail::define_expanded(name, body, stage, current, current, limits);
    }
};

} // namespace firestone::meta
