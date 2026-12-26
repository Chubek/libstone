#pragma once
#include "DeBruijn.hpp"

namespace Firestone::proof {
using Substitution = std::map<Term,Term>;
inline Term substitute_at(const Term& t, const Substitution& env, std::size_t depth, Budget& budget) {
    budget.tick();
    if (t.op() == Op::Free) {
        auto i = env.find(t);
        if (i != env.end()) {
            require(t.type() == i->second.type(), "free substitution type mismatch");
            return shift(i->second, static_cast<std::ptrdiff_t>(depth), 0, budget);
        }
    }
    std::vector<Term> args;
    for (const auto& a : t.args()) args.push_back(substitute_at(a, env, depth + (is_binder(t.op()) ? 1 : 0), budget));
    return rebuild(t, std::move(args));
}
inline Term substitute(const Term& t, const Substitution& env, Budget& budget) {
    return substitute_at(t, env, 0, budget);
}
}
