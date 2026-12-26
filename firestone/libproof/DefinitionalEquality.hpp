#pragma once
#include "Normalization.hpp"
namespace Firestone::proof {
inline bool definitionally_equal(const Theory& theory, const Term& a, const Term& b, Budget& budget) {
    theory.validate(a,budget); theory.validate(b,budget);
    return a.type() == b.type() && normalize(theory,a,budget) == normalize(theory,b,budget);
}
}
