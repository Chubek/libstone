#pragma once
#include "KindChecker.hpp"

namespace firestone::front {
struct Constraint {
    Type left, right;
    Span span{};
};
using Substitution = std::map<std::string, Type>;
namespace detail {
inline bool valid_type_variables(const Type &t, Id depth = 0) {
    if (depth > 256)
        throw std::length_error("type expansion limit");
    if (t.variable() && !t.args.empty())
        return false;
    for (const auto &arg : t.args)
        if (!valid_type_variables(arg, depth + 1))
            return false;
    return true;
}
inline Type apply_type(const Type &t, const Substitution &s, Id depth, Id &budget) {
    if (depth > 256 || !budget)
        throw std::length_error("type expansion limit");
    --budget;
    const Type *current = &t;
    while (current->variable()) {
        auto it = s.find(current->name);
        if (it == s.end())
            break;
        if (!budget)
            throw std::length_error("cyclic or excessive type substitution");
        --budget;
        current = &it->second;
    }
    Type result{current->name};
    for (auto &a : current->args)
        result.args.push_back(apply_type(a, s, depth + 1, budget));
    return result;
}
inline bool occurs(const std::string &v, const Type &t) {
    if (v == t.name)
        return true;
    for (auto &a : t.args)
        if (occurs(v, a))
            return true;
    return false;
}
} // namespace detail
inline Type substitute(const Type &type, const Substitution &s) {
    Id budget = 10000;
    return detail::apply_type(type, s, 0, budget);
}
struct Solution {
    Substitution bindings;
    Diagnostics errors;
};
inline Solution solve(const std::vector<Constraint> &equations) {
    Solution result;
    for (auto &e : equations) {
        if (!detail::valid_type_variables(e.left) || !detail::valid_type_variables(e.right)) {
            result.errors.push_back({e.span, "type variable cannot have arguments"});
            continue;
        }
        // Roll back partial matches when a later argument conflicts.
        std::vector<std::string> added;
        auto unify = [&](auto &self, const Type &lhs, const Type &rhs) -> bool {
            auto a = substitute(lhs, result.bindings), b = substitute(rhs, result.bindings);
            if (a == b)
                return true;
            if (!a.variable() && b.variable())
                std::swap(a, b);
            if (a.variable()) {
                if (detail::occurs(a.name, b))
                    return false;
                added.push_back(a.name);
                result.bindings.emplace(a.name, b);
                return true;
            }
            if (a.name != b.name || a.args.size() != b.args.size())
                return false;
            for (Id i = 0; i < a.args.size(); ++i)
                if (!self(self, a.args[i], b.args[i]))
                    return false;
            return true;
        };
        if (!unify(unify, e.left, e.right)) {
            for (auto &v : added)
                result.bindings.erase(v);
            result.errors.push_back({e.span, "cannot unify " + substitute(e.left, result.bindings).str() +
                                                 " with " + substitute(e.right, result.bindings).str()});
        }
    }
    return result;
}
} // namespace firestone::front
