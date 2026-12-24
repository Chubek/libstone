#pragma once
#include "Conversion.hpp"
#include "Imperative.hpp"

namespace firestone::type {

// A context maps term names to value types. Copies can be extended to model
// lexical scopes; binding an existing name shadows it in the new context.
using TypeContext = std::map<std::string, Type>;

inline TypeContext bind_type(TypeContext context, std::string name, Type type) {
    if (name.empty()) throw std::invalid_argument("empty term variable");
    validate(type);
    context.insert_or_assign(std::move(name), std::move(type));
    return context;
}

inline Type lookup_type(const TypeContext& context, const std::string& name) {
    if (name.empty()) throw std::invalid_argument("empty term variable");
    auto binding = context.find(name);
    if (binding == context.end()) throw std::invalid_argument("unbound term variable: " + name);
    validate(binding->second);
    return binding->second;
}

enum class JudgementConversion { Exact, Implicit };

namespace judgement_detail {

inline void validate_policy(JudgementConversion policy) {
    if (policy != JudgementConversion::Exact && policy != JudgementConversion::Implicit)
        throw std::invalid_argument("invalid judgement conversion policy");
}

inline bool matches_validated(const Type& actual, const Type& expected, JudgementConversion policy) {
    return actual == expected ||
           (policy == JudgementConversion::Implicit && actual.kind == Kind::Atomic &&
            expected.kind == Kind::Atomic && implicit_conversion(actual.scalar, expected.scalar));
}

} // namespace judgement_detail

// Check actual against expected. Structural types and variables compare
// exactly; optional widening applies only to top-level atomic value types.
// Void is permitted here for checking the result of a void-returning function.
inline bool type_matches(const Type& actual, const Type& expected,
                         JudgementConversion policy = JudgementConversion::Exact) {
    validate(actual, true);
    validate(expected, true);
    judgement_detail::validate_policy(policy);
    return judgement_detail::matches_validated(actual, expected, policy);
}

// An application judgement takes already inferred argument types. It does not
// instantiate type variables or insert conversions. Ill-typed calls throw.
inline Type judge_application(const Type& function, const std::vector<Type>& arguments,
                              JudgementConversion policy = JudgementConversion::Exact) {
    validate(function);
    judgement_detail::validate_policy(policy);
    if (function.kind != Kind::Function) throw std::invalid_argument("application requires function type");
    if (arguments.size() != function.parts.size() - 1) throw std::invalid_argument("function argument count differs");
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        validate(arguments[i]);
        if (!judgement_detail::matches_validated(arguments[i], function.parts[i + 1], policy))
            throw std::invalid_argument("function argument " + std::to_string(i + 1) + " type differs");
    }
    return function.parts[0];
}

} // namespace firestone::type
