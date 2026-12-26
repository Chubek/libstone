#pragma once
#include "DeBruijn.hpp"
namespace Firestone::proof {
inline Term lambda(const Term& v, const Term& body, Budget& budget) { return abstract(Op::Lambda, v, body, budget); }
inline Term forall(const Term& v, const Term& body, Budget& budget) { return abstract(Op::Forall, v, body, budget); }
inline Term exists(const Term& v, const Term& body, Budget& budget) { return abstract(Op::Exists, v, body, budget); }
}
