#pragma once
#include "DeBruijn.hpp"
namespace Firestone::proof {
using Context = std::set<Term>;
inline Context merge(Context a, const Context& b) { a.insert(b.begin(), b.end()); return a; }
inline bool fresh(const Context& context, const Term& variable, Budget& budget) {
    for (const auto& a : context) if (occurs_free(a, variable, budget)) return false;
    return true;
}
}
