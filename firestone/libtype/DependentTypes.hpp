#pragma once
#include "Atomic.hpp"

namespace firestone::type {

// A small, explicitly typed dependent lambda calculus. Pi and Lambda bind
// name in parts[1] only; parts[0] is the domain (or parameter annotation).
// Universe n has type Universe (n + 1); universes are not cumulative.
enum class DependentKind { Variable, Universe, Atomic, Pi, Lambda, Apply };

struct DependentTerm {
    DependentKind kind = DependentKind::Variable;
    std::string name;
    std::size_t level = 0;
    Atomic scalar;
    std::vector<DependentTerm> parts;

    static DependentTerm variable(std::string name) { return {DependentKind::Variable, std::move(name), 0, {}, {}}; }
    static DependentTerm universe(std::size_t level = 0) { return {DependentKind::Universe, {}, level, {}, {}}; }
    static DependentTerm atomic(Atomic scalar) { return {DependentKind::Atomic, {}, 0, std::move(scalar), {}}; }
    static DependentTerm pi(std::string name, DependentTerm domain, DependentTerm codomain) {
        return binary(DependentKind::Pi, std::move(name), std::move(domain), std::move(codomain));
    }
    static DependentTerm lambda(std::string name, DependentTerm domain, DependentTerm body) {
        return binary(DependentKind::Lambda, std::move(name), std::move(domain), std::move(body));
    }
    static DependentTerm apply(DependentTerm function, DependentTerm argument) {
        return binary(DependentKind::Apply, {}, std::move(function), std::move(argument));
    }

private:
    static DependentTerm binary(DependentKind kind, std::string name, DependentTerm&& first, DependentTerm&& second) {
        DependentTerm result{kind, std::move(name), 0, {}, {}};
        result.parts.reserve(2);
        result.parts.push_back(std::move(first));
        result.parts.push_back(std::move(second));
        return result;
    }
};

inline void validate(const DependentTerm& term) {
    if (term.kind != DependentKind::Atomic && term.scalar != Atomic{})
        throw std::invalid_argument("unexpected dependent term scalar");
    if (term.kind != DependentKind::Universe && term.level != 0)
        throw std::invalid_argument("unexpected universe level");
    switch (term.kind) {
    case DependentKind::Variable:
        if (term.name.empty() || !term.parts.empty()) throw std::invalid_argument("invalid dependent variable");
        break;
    case DependentKind::Universe:
        if (!term.name.empty() || !term.parts.empty()) throw std::invalid_argument("invalid universe");
        break;
    case DependentKind::Atomic:
        if (!term.name.empty() || !term.parts.empty() || !valid_atomic(term.scalar))
            throw std::invalid_argument("invalid dependent atomic type");
        break;
    case DependentKind::Pi:
    case DependentKind::Lambda:
        if (term.name.empty() || term.parts.size() != 2) throw std::invalid_argument("invalid dependent binder");
        break;
    case DependentKind::Apply:
        if (!term.name.empty() || term.parts.size() != 2) throw std::invalid_argument("invalid dependent application");
        break;
    default: throw std::invalid_argument("invalid dependent term kind");
    }
    for (const auto& part : term.parts) validate(part);
}

namespace dependent_detail {
inline bool binder(DependentKind kind) { return kind == DependentKind::Pi || kind == DependentKind::Lambda; }

inline std::set<std::string> free(const DependentTerm& term) {
    if (term.kind == DependentKind::Variable) return {term.name};
    std::set<std::string> result;
    for (std::size_t i = 0; i < term.parts.size(); ++i) {
        auto names = free(term.parts[i]);
        if (i == 1 && binder(term.kind)) names.erase(term.name);
        result.merge(names);
    }
    return result;
}

inline void gather(const DependentTerm& term, std::set<std::string>& names) {
    if (!term.name.empty()) names.insert(term.name);
    for (const auto& part : term.parts) gather(part, names);
}

inline bool occurs_free(const DependentTerm& term, const std::string& variable) {
    if (term.kind == DependentKind::Variable) return term.name == variable;
    if (binder(term.kind))
        return occurs_free(term.parts[0], variable) ||
               (term.name != variable && occurs_free(term.parts[1], variable));
    for (const auto& part : term.parts)
        if (occurs_free(part, variable)) return true;
    return false;
}

inline DependentTerm subst(const DependentTerm& term, const std::string& variable,
                           const DependentTerm& replacement, const std::set<std::string>& replacement_free) {
    if (term.kind == DependentKind::Variable) return term.name == variable ? replacement : term;
    DependentTerm result{term.kind, term.name, term.level, term.scalar, {}};
    result.parts.reserve(term.parts.size());
    if (!binder(term.kind)) {
        for (const auto& part : term.parts)
            result.parts.push_back(subst(part, variable, replacement, replacement_free));
        return result;
    }
    result.parts.push_back(subst(term.parts[0], variable, replacement, replacement_free));
    const auto& body = term.parts[1];
    if (term.name == variable) {
        result.parts.push_back(body);
    } else if (replacement_free.count(term.name) && occurs_free(body, variable)) {
        auto names = replacement_free;
        gather(term, names);
        names.insert(variable);
        do { result.name += "'"; } while (names.count(result.name));
        auto renamed = subst(body, term.name, DependentTerm::variable(result.name), {result.name});
        result.parts.push_back(subst(renamed, variable, replacement, replacement_free));
    } else {
        result.parts.push_back(subst(body, variable, replacement, replacement_free));
    }
    return result;
}

inline DependentTerm weak_head(DependentTerm term, std::size_t& fuel) {
    // Keep pending arguments on the heap: an unchecked term may reduce back to
    // itself repeatedly, so each beta step must not consume a stack frame.
    std::vector<DependentTerm> arguments;
    for (;;) {
        if (fuel == 0) throw std::runtime_error("dependent normalization limit exceeded");
        --fuel;
        if (term.kind == DependentKind::Apply) {
            arguments.push_back(std::move(term.parts[1]));
            auto function = std::move(term.parts[0]);
            term = std::move(function);
        } else if (term.kind == DependentKind::Lambda && !arguments.empty()) {
            const auto& argument = arguments.back();
            term = subst(term.parts[1], term.name, argument, free(argument));
            arguments.pop_back();
        } else {
            for (auto it = arguments.rbegin(); it != arguments.rend(); ++it)
                term = DependentTerm::apply(std::move(term), std::move(*it));
            return term;
        }
    }
}

inline DependentTerm normalize(DependentTerm term, std::size_t& fuel) {
    auto result = weak_head(std::move(term), fuel);
    for (auto& part : result.parts) part = normalize(std::move(part), fuel);
    return result;
}
} // namespace dependent_detail

inline std::set<std::string> free_variables(const DependentTerm& term) {
    validate(term);
    return dependent_detail::free(term);
}

inline DependentTerm substitute(const DependentTerm& term, const std::string& variable, const DependentTerm& replacement) {
    validate(term); validate(replacement);
    if (variable.empty()) throw std::invalid_argument("empty dependent variable");
    return dependent_detail::subst(term, variable, replacement, dependent_detail::free(replacement));
}

inline bool alpha_equivalent(const DependentTerm& left, const DependentTerm& right) {
    validate(left); validate(right);
    std::vector<std::string> a_bound, b_bound;
    auto binding = [](const std::vector<std::string>& bound, const std::string& name) {
        for (std::size_t i = bound.size(); i > 0; --i) if (bound[i - 1] == name) return bound.size() - i;
        return ir::invalid_id;
    };
    std::function<bool(const DependentTerm&, const DependentTerm&)> equal =
        [&](const DependentTerm& a, const DependentTerm& b) {
        if (a.kind != b.kind || a.level != b.level || a.scalar != b.scalar) return false;
        if (a.kind == DependentKind::Variable) {
            auto ai = binding(a_bound, a.name), bi = binding(b_bound, b.name);
            return ai == bi && (ai != ir::invalid_id || a.name == b.name);
        }
        if (dependent_detail::binder(a.kind)) {
            if (!equal(a.parts[0], b.parts[0])) return false;
            a_bound.push_back(a.name); b_bound.push_back(b.name);
            bool result = equal(a.parts[1], b.parts[1]);
            a_bound.pop_back(); b_bound.pop_back();
            return result;
        }
        for (std::size_t i = 0; i < a.parts.size(); ++i)
            if (!equal(a.parts[i], b.parts[i])) return false;
        return true;
    };
    return equal(left, right);
}

// Reduce only the head: arguments of a neutral application, binder annotations
// and binder bodies are left untouched. The limit has the same units as normalize.
inline DependentTerm weak_head_normalize(const DependentTerm& term, std::size_t limit = 100000) {
    validate(term);
    return dependent_detail::weak_head(term, limit);
}

// The limit bounds traversal as well as beta reduction, including for untyped
// input, which need not terminate. Exhaustion throws rather than guessing.
inline DependentTerm normalize(const DependentTerm& term, std::size_t limit = 100000) {
    validate(term);
    return dependent_detail::normalize(term, limit);
}

inline bool definitionally_equal(const DependentTerm& left, const DependentTerm& right, std::size_t limit = 100000) {
    validate(left); validate(right);
    auto a = dependent_detail::normalize(left, limit);
    auto b = dependent_detail::normalize(right, limit);
    return alpha_equivalent(a, b);
}

// Ordered declarations: each type may refer only to preceding declarations.
// Inference rejects binder shadowing to keep dependent context types unambiguous.
using DependentContext = std::vector<std::pair<std::string, DependentTerm>>;

namespace dependent_detail {
inline DependentTerm infer(const DependentTerm& term, DependentContext& context) {
    switch (term.kind) {
    case DependentKind::Variable:
        for (auto it = context.rbegin(); it != context.rend(); ++it)
            if (it->first == term.name) return it->second;
        throw std::invalid_argument("unbound dependent variable: " + term.name);
    case DependentKind::Universe:
        if (term.level == std::numeric_limits<std::size_t>::max()) throw std::overflow_error("universe level overflow");
        return DependentTerm::universe(term.level + 1);
    case DependentKind::Atomic: return DependentTerm::universe();
    case DependentKind::Pi:
    case DependentKind::Lambda: {
        for (const auto& entry : context)
            if (entry.first == term.name) throw std::invalid_argument("dependent binder shadows context");
        auto domain_sort = weak_head_normalize(infer(term.parts[0], context));
        if (domain_sort.kind != DependentKind::Universe) throw std::invalid_argument("dependent domain is not a type");
        context.emplace_back(term.name, term.parts[0]);
        auto body_type = infer(term.parts[1], context);
        context.pop_back();
        if (term.kind == DependentKind::Lambda)
            return DependentTerm::pi(term.name, term.parts[0], std::move(body_type));
        auto body_sort = weak_head_normalize(body_type);
        if (body_sort.kind != DependentKind::Universe) throw std::invalid_argument("dependent codomain is not a type");
        return DependentTerm::universe(std::max(domain_sort.level, body_sort.level));
    }
    case DependentKind::Apply: {
        auto function_type = firestone::type::normalize(infer(term.parts[0], context));
        if (function_type.kind != DependentKind::Pi) throw std::invalid_argument("dependent application requires a Pi type");
        auto argument_type = infer(term.parts[1], context);
        if (!definitionally_equal(function_type.parts[0], argument_type))
            throw std::invalid_argument("dependent argument type differs");
        return subst(function_type.parts[1], function_type.name, term.parts[1], free(term.parts[1]));
    }
    }
    throw std::invalid_argument("invalid dependent term kind");
}
} // namespace dependent_detail

inline DependentTerm infer(const DependentTerm& term, const DependentContext& context = {}) {
    validate(term);
    DependentContext checked;
    checked.reserve(context.size());
    for (const auto& entry : context) {
        if (entry.first.empty()) throw std::invalid_argument("empty dependent context name");
        for (const auto& previous : checked)
            if (previous.first == entry.first) throw std::invalid_argument("duplicate dependent context name");
        validate(entry.second);
        auto sort = weak_head_normalize(dependent_detail::infer(entry.second, checked));
        if (sort.kind != DependentKind::Universe) throw std::invalid_argument("dependent context entry is not a type");
        checked.push_back(entry);
    }
    return dependent_detail::infer(term, checked);
}

} // namespace firestone::type
