#pragma once

#include "Common.hpp"

namespace firestone::meta {

// Request one syntax value when this escape reaches the active quotation level.
inline Syntax unquote(Syntax expression) {
    SyntaxList operand;
    operand.push_back(std::move(expression));
    return {SyntaxKind::unquote, {}, std::move(operand), 0};
}

} // namespace firestone::meta
