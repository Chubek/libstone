#pragma once
#include "Theory.hpp"
namespace Firestone::proof {
// Strong beta and transparent delta normalization, not an unrestricted rewrite engine.
// Definitions are acyclic by construction. Arithmetic is separately reflected.
inline Term normalize(const Theory& theory, const Term& t, Budget& budget, std::size_t recursion = 1) {
    budget.tick(); budget.depth(recursion);
    if (t.op() == Op::Constant) {
        auto i = theory.definitions().find(t.symbol());
        if (i != theory.definitions().end()) return normalize(theory,i->second,budget,recursion+1);
    }
    std::vector<Term> a;
    for (const auto& child : t.args()) a.push_back(normalize(theory,child,budget,recursion+1));
    if (t.op() == Op::Apply && a[0].op() == Op::Lambda)
        return normalize(theory,instantiate(a[0],a[1],budget),budget,recursion+1);
    return rebuild(t,std::move(a));
}
}
