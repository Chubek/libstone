#pragma once

#include "Common.hpp"

#include <optional>
#include <stdexcept>
#include <utility>

namespace firestone::meta {

// Delegate the whole invocation and its live expansion context to a procedure.
class ProceduralMacro {
public:
    explicit ProceduralMacro(Macro procedure)
        : procedure_(std::move(procedure)) {
        if (!procedure_) {
            throw std::invalid_argument("ProceduralMacro requires a procedure");
        }
    }

    [[nodiscard]] std::optional<Syntax> operator()(const Syntax& invocation,
                                                   ExpansionContext& context) const {
        validate_syntax(invocation);
        auto result = procedure_(invocation, context);
        if (result) validate_syntax(*result);
        return result;
    }

private:
    Macro procedure_;
};

} // namespace firestone::meta
