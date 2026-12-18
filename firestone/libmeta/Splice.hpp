#pragma once

#include "Common.hpp"

namespace firestone::meta {

// Request a list of syntax values for insertion into the enclosing form.
inline Syntax splice(Syntax expression) {
    SyntaxList operand;
    operand.push_back(std::move(expression));
    return {SyntaxKind::splice, {}, std::move(operand), 0};
}

} // namespace firestone::meta
