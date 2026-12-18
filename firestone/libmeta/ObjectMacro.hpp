#pragma once

#include "Common.hpp"

#include <optional>
#include <utility>

namespace firestone::meta {

// Register under the identifier's name to replace bare references with a copy.
class ObjectMacro {
public:
    explicit ObjectMacro(Syntax replacement)
        : replacement_(std::move(replacement)) {
        validate_syntax(replacement_);
    }

    [[nodiscard]] std::optional<Syntax> operator()(const Syntax& invocation,
                                                   ExpansionContext&) const {
        if (invocation.kind != SyntaxKind::identifier) {
            return std::nullopt;
        }
        validate_syntax(invocation);
        return replacement_;
    }

private:
    Syntax replacement_;
};

} // namespace firestone::meta
