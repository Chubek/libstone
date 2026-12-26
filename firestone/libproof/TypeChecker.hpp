#pragma once
#include "Theory.hpp"
namespace Firestone::proof {
inline Type checked_type(const Theory& theory, const Term& term, Limits limits = {}) {
    Budget budget(limits); theory.validate(term,budget); return term.type();
}
}
