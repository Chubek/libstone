#pragma once
#include "Atomic.hpp"

namespace firestone::type {

// Variables here are named base types, not unification metavariables.
enum class SKind { Atomic, Variable, Arrow };
struct SType {
    SKind kind = SKind::Variable;
    std::string name;
    Atomic scalar;
    // Arrow parts are (argument, result).
    std::vector<SType> parts;

    static SType atomic(Atomic type) { return {SKind::Atomic, {}, std::move(type), {}}; }
    static SType variable(std::string name) { return {SKind::Variable, std::move(name), {}, {}}; }
    static SType arrow(SType argument, SType result) {
        SType type{SKind::Arrow, {}, {}, {}};
        type.parts.reserve(2);
        type.parts.push_back(std::move(argument));
        type.parts.push_back(std::move(result));
        return type;
    }
    friend bool operator==(const SType& a, const SType& b) {
        return a.kind == b.kind && a.name == b.name && a.scalar == b.scalar && a.parts == b.parts;
    }
    friend bool operator!=(const SType& a, const SType& b) { return !(a == b); }
};

inline void validate(const SType& type) {
    if (type.kind != SKind::Atomic && type.scalar != Atomic{}) throw std::invalid_argument("unexpected STLC scalar");
    switch (type.kind) {
    case SKind::Atomic:
        if (!valid_atomic(type.scalar) || !type.name.empty() || !type.parts.empty())
            throw std::invalid_argument("invalid STLC atomic type");
        break;
    case SKind::Variable:
        if (type.name.empty() || !type.parts.empty()) throw std::invalid_argument("invalid STLC base type");
        break;
    case SKind::Arrow:
        if (!type.name.empty() || type.parts.size() != 2) throw std::invalid_argument("invalid STLC arrow");
        break;
    default: throw std::invalid_argument("invalid STLC type kind");
    }
    for (const auto& part : type.parts) validate(part);
}

enum class STermKind { Variable, Lambda, Apply };
struct STerm {
    STermKind kind = STermKind::Variable;
    std::string name;
    std::optional<SType> annotation;
    std::vector<STerm> parts;

    static STerm variable(std::string name) { return {STermKind::Variable, std::move(name), {}, {}}; }
    static STerm lambda(std::string name, SType type, STerm body) {
        STerm term{STermKind::Lambda, std::move(name), std::move(type), {}};
        term.parts.push_back(std::move(body));
        return term;
    }
    static STerm apply(STerm function, STerm argument) {
        STerm term{STermKind::Apply, {}, {}, {}};
        term.parts.reserve(2);
        term.parts.push_back(std::move(function));
        term.parts.push_back(std::move(argument));
        return term;
    }
};

inline void validate(const STerm& term) {
    switch (term.kind) {
    case STermKind::Variable:
        if (term.name.empty() || term.annotation || !term.parts.empty()) throw std::invalid_argument("invalid STLC variable");
        break;
    case STermKind::Lambda:
        if (term.name.empty() || !term.annotation || term.parts.size() != 1) throw std::invalid_argument("invalid STLC lambda");
        validate(*term.annotation);
        break;
    case STermKind::Apply:
        if (!term.name.empty() || term.annotation || term.parts.size() != 2) throw std::invalid_argument("invalid STLC application");
        break;
    default: throw std::invalid_argument("invalid STLC term kind");
    }
    for (const auto& part : term.parts) validate(part);
}

using SEnvironment = std::map<std::string, SType>;

namespace stlc_detail {
inline SType infer(const STerm& term, const SEnvironment& env, std::vector<const STerm*>& binders) {
    if (term.kind == STermKind::Variable) {
        for (auto it = binders.rbegin(); it != binders.rend(); ++it)
            if ((*it)->name == term.name) return *(*it)->annotation;
        auto it = env.find(term.name);
        if (it == env.end()) throw std::invalid_argument("unbound term variable: " + term.name);
        validate(it->second);
        return it->second;
    }
    if (term.kind == STermKind::Lambda) {
        binders.push_back(&term);
        auto result = infer(term.parts[0], env, binders);
        binders.pop_back();
        return SType::arrow(*term.annotation, std::move(result));
    }
    auto function = infer(term.parts[0], env, binders);
    auto argument = infer(term.parts[1], env, binders);
    if (function.kind != SKind::Arrow || function.parts[0] != argument)
        throw std::invalid_argument("function argument type differs");
    return std::move(function.parts[1]);
}

inline std::set<std::string> free(const STerm& term) {
    if (term.kind == STermKind::Variable) return {term.name};
    auto names = free(term.parts[0]);
    if (term.kind == STermKind::Lambda) {
        names.erase(term.name);
    } else {
        auto argument = free(term.parts[1]);
        names.merge(argument);
    }
    return names;
}

inline bool occurs_free(const STerm& term, const std::string& variable) {
    if (term.kind == STermKind::Variable) return term.name == variable;
    if (term.kind == STermKind::Lambda && term.name == variable) return false;
    for (const auto& part : term.parts)
        if (occurs_free(part, variable)) return true;
    return false;
}

inline void gather(const STerm& term, std::set<std::string>& names) {
    if (!term.name.empty()) names.insert(term.name);
    for (const auto& part : term.parts) gather(part, names);
}

inline STerm subst(const STerm& term, const std::string& target, const STerm& replacement,
                   const std::set<std::string>& replacement_free, std::set<std::string>& names) {
    if (term.kind == STermKind::Variable) return term.name == target ? replacement : term;
    if (term.kind == STermKind::Lambda) {
        if (term.name == target) return term;
        const auto& body = term.parts[0];
        if (replacement_free.count(term.name) && occurs_free(body, target)) {
            auto fresh = term.name;
            do { fresh += "'"; } while (!names.insert(fresh).second);
            auto renamed = subst(body, term.name, STerm::variable(fresh), {fresh}, names);
            return STerm::lambda(fresh, *term.annotation, subst(renamed, target, replacement, replacement_free, names));
        }
        return STerm::lambda(term.name, *term.annotation, subst(body, target, replacement, replacement_free, names));
    }
    // Visit the function first so fresh-name selection follows term order.
    auto function = subst(term.parts[0], target, replacement, replacement_free, names);
    auto argument = subst(term.parts[1], target, replacement, replacement_free, names);
    return STerm::apply(std::move(function), std::move(argument));
}

inline STerm substitute(const STerm& term, const std::string& target, const STerm& replacement) {
    auto replacement_free = free(replacement);
    auto names = replacement_free;
    names.insert(target);
    gather(term, names);
    gather(replacement, names);
    return subst(term, target, replacement, replacement_free, names);
}

inline bool step(STerm& term, std::size_t& steps_left) {
    if (term.kind == STermKind::Apply && term.parts[0].kind == STermKind::Lambda) {
        if (steps_left == 0) throw std::runtime_error("STLC normalization step limit exceeded");
        const auto& lambda = term.parts[0];
        term = substitute(lambda.parts[0], lambda.name, term.parts[1]);
        --steps_left;
        return true;
    }
    for (auto& part : term.parts)
        if (step(part, steps_left)) return true;
    return false;
}
} // namespace stlc_detail

inline SType infer(const STerm& term, SEnvironment environment = {}) {
    validate(term);
    std::vector<const STerm*> binders;
    return stlc_detail::infer(term, environment, binders);
}

inline std::set<std::string> free_variables(const STerm& term) {
    validate(term);
    return stlc_detail::free(term);
}

inline bool alpha_equivalent(const STerm& left, const STerm& right) {
    validate(left); validate(right);
    std::vector<std::string> a_bound, b_bound;
    auto binding = [](const std::vector<std::string>& bound, const std::string& name) {
        for (std::size_t i = bound.size(); i > 0; --i)
            if (bound[i - 1] == name) return bound.size() - i;
        return ir::invalid_id;
    };
    std::function<bool(const STerm&, const STerm&)> equal = [&](const STerm& a, const STerm& b) {
        if (a.kind != b.kind || a.annotation != b.annotation) return false;
        if (a.kind == STermKind::Variable) {
            auto ai = binding(a_bound, a.name), bi = binding(b_bound, b.name);
            return ai == bi && (ai != ir::invalid_id || a.name == b.name);
        }
        if (a.kind == STermKind::Lambda) { a_bound.push_back(a.name); b_bound.push_back(b.name); }
        bool result = true;
        for (std::size_t i = 0; i < a.parts.size(); ++i)
            if (!equal(a.parts[i], b.parts[i])) { result = false; break; }
        if (a.kind == STermKind::Lambda) { a_bound.pop_back(); b_bound.pop_back(); }
        return result;
    };
    return equal(left, right);
}

// Substitute free occurrences, renaming binders when necessary to avoid capture.
inline STerm substitute(const STerm& term, const std::string& variable, const STerm& replacement) {
    validate(term); validate(replacement);
    if (variable.empty()) throw std::invalid_argument("empty term variable");
    return stlc_detail::substitute(term, variable, replacement);
}

// One leftmost-outermost beta step, including under lambdas; empty means normal form.
inline std::optional<STerm> beta_step(const STerm& term) {
    validate(term);
    auto result = term;
    std::size_t steps_left = 1;
    if (!stlc_detail::step(result, steps_left)) return {};
    return result;
}

// The limit also protects callers reducing unchecked, potentially untypable terms.
inline STerm normalize(STerm term, std::size_t max_steps = 10000) {
    validate(term);
    while (stlc_detail::step(term, max_steps)) {}
    return term;
}

// Compare beta normal forms modulo renaming of bound variables. The step
// limit applies to each input separately; exhaustion throws.
inline bool definitionally_equal(const STerm& left, const STerm& right, std::size_t max_steps = 10000) {
    auto a = normalize(left, max_steps);
    auto b = normalize(right, max_steps);
    return alpha_equivalent(a, b);
}

} // namespace firestone::type
