#pragma once
#include "Term.hpp"

namespace Firestone::proof {
inline Term shift(const Term& t, std::ptrdiff_t amount, std::size_t cutoff, Budget& budget) {
    budget.tick(); budget.depth(t.depth());
    if (t.op() == Op::Bound && t.index() >= cutoff) {
        // Avoid signed overflow for caller-provided shifts.
        bounded(amount >= -static_cast<std::ptrdiff_t>(structural_depth) &&
                amount <= static_cast<std::ptrdiff_t>(structural_depth), "shift limit");
        auto n = static_cast<std::ptrdiff_t>(t.index()) + amount;
        require(n >= 0 && static_cast<std::size_t>(n) >= cutoff, "escaping de Bruijn index");
        return Term::bound(static_cast<std::size_t>(n), t.type());
    }
    std::vector<Term> a;
    if (is_binder(t.op())) bounded(cutoff < std::numeric_limits<std::size_t>::max(), "shift cutoff limit");
    for (const auto& c : t.args()) a.push_back(shift(c, amount, cutoff + (is_binder(t.op()) ? 1 : 0), budget));
    return rebuild(t, std::move(a));
}
inline Term instantiate_at(const Term& t, const Term& value, std::size_t level, Budget& budget) {
    budget.tick(); budget.depth(t.depth());
    if (t.op() == Op::Bound) {
        if (t.index() == level) {
            require(t.type() == value.type(), "substitution type mismatch");
            return shift(value, static_cast<std::ptrdiff_t>(level), 0, budget);
        }
        if (t.index() > level) return Term::bound(t.index()-1, t.type());
        return t;
    }
    std::vector<Term> a;
    if (is_binder(t.op())) bounded(level < std::numeric_limits<std::size_t>::max(), "substitution level limit");
    for (const auto& c : t.args()) a.push_back(instantiate_at(c, value, level + (is_binder(t.op()) ? 1 : 0), budget));
    return rebuild(t, std::move(a));
}
inline Term instantiate(const Term& binder, const Term& value, Budget& budget) {
    require(is_binder(binder.op()) && binder.binder_type() == value.type(), "binder substitution mismatch");
    return instantiate_at(binder.args()[0], value, 0, budget);
}
inline Term abstract_at(const Term& t, const Term& variable, std::size_t level, Budget& budget) {
    budget.tick(); budget.depth(t.depth());
    if (t.op() == Op::Free && t == variable) return Term::bound(level, t.type());
    if (t.op() == Op::Bound && t.index() >= level) return Term::bound(t.index()+1, t.type());
    std::vector<Term> a;
    if (is_binder(t.op())) bounded(level < std::numeric_limits<std::size_t>::max(), "abstraction level limit");
    for (const auto& c : t.args()) a.push_back(abstract_at(c, variable, level + (is_binder(t.op()) ? 1 : 0), budget));
    return rebuild(t, std::move(a));
}
inline Term abstract(Op kind, const Term& variable, const Term& body, Budget& budget) {
    require(variable.op() == Op::Free, "abstraction requires free variable");
    return Term::bind(kind, variable.type(), abstract_at(body, variable, 0, budget));
}
inline void collect_free(const Term& t, std::set<Term>& out, Budget& budget) {
    budget.tick();
    if (t.op() == Op::Free) out.insert(t);
    for (const auto& a : t.args()) collect_free(a, out, budget);
}
inline bool occurs_free(const Term& t, const Term& v, Budget& budget) {
    budget.tick(); if (t.op() == Op::Free && t == v) return true;
    for (const auto& a : t.args()) if (occurs_free(a, v, budget)) return true;
    return false;
}
}
