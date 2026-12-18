#pragma once

#include "Common.hpp"

#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string_view>
#include <type_traits>

namespace firestone::meta {

// Existing syntax keeps its shape and lexical scopes.
inline Syntax lift(Syntax syntax) {
    validate_syntax(syntax);
    return syntax;
}

// Text becomes an opaque atom; no parsing or escaping is performed.
inline Syntax lift(std::string_view text) {
    return Syntax::atom(std::string(text));
}

inline Syntax lift(const char* text) {
    if (!text) throw std::invalid_argument("cannot lift a null string");
    return lift(std::string_view(text));
}

// Booleans become "true" or "false"; other integers (including character
// types) become decimal text. Floating-point text uses the classic locale and
// enough precision to round-trip finite values.
template <typename Scalar, std::enable_if_t<std::is_arithmetic_v<Scalar>, int> = 0>
Syntax lift(Scalar value) {
    if constexpr (std::is_same_v<Scalar, bool>) {
        return Syntax::atom(value ? "true" : "false");
    } else if constexpr (std::is_integral_v<Scalar>) {
        return Syntax::atom(std::to_string(value));
    } else {
        std::ostringstream text;
        text.imbue(std::locale::classic());
        text << std::setprecision(std::numeric_limits<Scalar>::max_digits10) << value;
        return Syntax::atom(text.str());
    }
}

} // namespace firestone::meta
