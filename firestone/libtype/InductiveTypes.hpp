#pragma once
#include "SystemF.hpp"

namespace firestone::type {

// A monomorphic declaration. In argument types, the free variable named
// `name` denotes this inductive type; other free variables are not allowed.
// Constructor arguments are listed separately from their implicit result.
struct InductiveConstructor {
    std::string name;
    std::vector<FType> arguments;
};

struct InductiveType {
    std::string name;
    std::vector<InductiveConstructor> constructors;
};

namespace inductive_detail {
inline bool positive(const FType& type, const std::string& recursive_name, bool in_domain = false) {
    switch (type.kind) {
    case FKind::Atomic: return true;
    case FKind::Variable: return !in_domain || type.name != recursive_name;
    case FKind::Arrow:
        return positive(type.parts[0], recursive_name, true) &&
               positive(type.parts[1], recursive_name, in_domain);
    case FKind::Forall:
        return type.name == recursive_name || positive(type.parts[0], recursive_name, in_domain);
    }
    return false;
}
} // namespace inductive_detail

// Strict positivity: a recursive occurrence may occur in an arrow's result,
// but not anywhere in its domain (even under another negative occurrence).
// A forall may shadow the recursive name.
inline bool strictly_positive(const FType& type, const std::string& recursive_name) {
    validate(type);
    if (recursive_name.empty()) throw std::invalid_argument("empty recursive type name");
    return inductive_detail::positive(type, recursive_name);
}

inline void validate(const InductiveType& type) {
    if (type.name.empty()) throw std::invalid_argument("empty inductive type name");
    std::set<std::string> names;
    for (const auto& constructor : type.constructors) {
        if (constructor.name.empty() || !names.insert(constructor.name).second)
            throw std::invalid_argument("invalid inductive constructor name");
        for (const auto& argument : constructor.arguments) {
            for (const auto& variable : free_variables(argument))
                if (variable != type.name) throw std::invalid_argument("unbound inductive type variable: " + variable);
            if (!inductive_detail::positive(argument, type.name))
                throw std::invalid_argument("non-positive inductive occurrence");
        }
    }
}

inline const InductiveConstructor& inductive_constructor(const InductiveType& type, const std::string& name) {
    validate(type);
    for (const auto& constructor : type.constructors)
        if (constructor.name == name) return constructor;
    throw std::invalid_argument("unknown inductive constructor: " + name);
}

// The result is a curried System F type. Its free self variable is nominal:
// callers must interpret it in the context of this declaration.
inline FType constructor_type(const InductiveType& type, const std::string& name) {
    const auto& constructor = inductive_constructor(type, name);
    auto result = FType::variable(type.name);
    for (auto it = constructor.arguments.rbegin(); it != constructor.arguments.rend(); ++it)
        result = FType::arrow(*it, std::move(result));
    return result;
}

// Check a fully applied constructor against its declared argument types.
inline FType construct(const InductiveType& type, const std::string& name,
                       const std::vector<FType>& arguments = {}) {
    const auto& constructor = inductive_constructor(type, name);
    if (arguments.size() != constructor.arguments.size())
        throw std::invalid_argument("inductive constructor argument count differs");
    for (std::size_t i = 0; i < arguments.size(); ++i)
        if (!alpha_equivalent(constructor.arguments[i], arguments[i]))
            throw std::invalid_argument("inductive constructor argument type differs");
    return FType::variable(type.name);
}

// List uncovered constructors in declaration order. Unknown or duplicate cases
// are errors even if every constructor is covered.
inline std::vector<std::string> missing_inductive_cases(const InductiveType& type,
                                                        const std::vector<std::string>& cases) {
    validate(type);
    std::set<std::string> missing;
    for (const auto& constructor : type.constructors) missing.insert(constructor.name);
    std::set<std::string> seen;
    for (const auto& name : cases) {
        if (!seen.insert(name).second) throw std::invalid_argument("duplicate inductive case: " + name);
        if (!missing.erase(name)) throw std::invalid_argument("unknown inductive constructor: " + name);
    }
    std::vector<std::string> result;
    result.reserve(missing.size());
    for (const auto& constructor : type.constructors)
        if (missing.count(constructor.name)) result.push_back(constructor.name);
    return result;
}

// An empty declaration is exhaustive with no cases.
inline bool exhaustive(const InductiveType& type, const std::vector<std::string>& cases) {
    return missing_inductive_cases(type, cases).empty();
}

} // namespace firestone::type
