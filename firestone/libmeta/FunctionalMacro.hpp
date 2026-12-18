#pragma once

#include "Common.hpp"

#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>

namespace firestone::meta {

// Transform the children of a form in their original order. The transform
// receives only the arguments and may decline, for example on an arity mismatch.
class FunctionalMacro {
public:
    using Transform = std::function<std::optional<Syntax>(const SyntaxList&)>;

    explicit FunctionalMacro(Transform transform)
        : transform_(std::move(transform)) {
        if (!transform_) {
            throw std::invalid_argument("FunctionalMacro requires a transform");
        }
    }

    [[nodiscard]] std::optional<Syntax> operator()(const Syntax& invocation,
                                                   ExpansionContext&) const {
        if (invocation.kind != SyntaxKind::form) {
            return std::nullopt;
        }
        validate_syntax(invocation);
        auto result = transform_(invocation.children);
        if (result) validate_syntax(*result);
        return result;
    }

private:
    Transform transform_;
};

} // namespace firestone::meta
