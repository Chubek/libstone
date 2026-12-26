#pragma once
#include "Judgment.hpp"
namespace Firestone::proof {
enum class Rule {
    Assume, Weaken, Truth, FalseElim, ImpIntro, ImpElim, AndIntro, AndLeft, AndRight,
    OrLeft, OrRight, OrElim, NotIntro, NotElim, ExcludedMiddle,
    Refl, Sym, Trans, AppCong, AbsCong, EqMp, EqSubst, Congruence, Beta, Eta, Convert,
    ForallIntro, ForallElim, ExistsIntro, ExistsElim, Substitute,
    Definition, Axiom, NatInduction, Finite, RUP, Linear, Divisibility, FunExt, BoolExt, QuantCong, RAT, BitBlastRUP
};
inline const char* rule_name(Rule rule) {
    switch(rule) {
#define FIRESTONE_PROOF_RULE(r) case Rule::r: return #r
    FIRESTONE_PROOF_RULE(Assume); FIRESTONE_PROOF_RULE(Weaken); FIRESTONE_PROOF_RULE(Truth);
    FIRESTONE_PROOF_RULE(FalseElim); FIRESTONE_PROOF_RULE(ImpIntro); FIRESTONE_PROOF_RULE(ImpElim);
    FIRESTONE_PROOF_RULE(AndIntro); FIRESTONE_PROOF_RULE(AndLeft); FIRESTONE_PROOF_RULE(AndRight);
    FIRESTONE_PROOF_RULE(OrLeft); FIRESTONE_PROOF_RULE(OrRight); FIRESTONE_PROOF_RULE(OrElim);
    FIRESTONE_PROOF_RULE(NotIntro); FIRESTONE_PROOF_RULE(NotElim); FIRESTONE_PROOF_RULE(ExcludedMiddle);
    FIRESTONE_PROOF_RULE(Refl); FIRESTONE_PROOF_RULE(Sym); FIRESTONE_PROOF_RULE(Trans);
    FIRESTONE_PROOF_RULE(AppCong); FIRESTONE_PROOF_RULE(AbsCong); FIRESTONE_PROOF_RULE(EqMp);
    FIRESTONE_PROOF_RULE(EqSubst); FIRESTONE_PROOF_RULE(Congruence); FIRESTONE_PROOF_RULE(Beta);
    FIRESTONE_PROOF_RULE(Eta); FIRESTONE_PROOF_RULE(Convert); FIRESTONE_PROOF_RULE(ForallIntro);
    FIRESTONE_PROOF_RULE(ForallElim); FIRESTONE_PROOF_RULE(ExistsIntro); FIRESTONE_PROOF_RULE(ExistsElim);
    FIRESTONE_PROOF_RULE(Substitute); FIRESTONE_PROOF_RULE(Definition); FIRESTONE_PROOF_RULE(Axiom);
    FIRESTONE_PROOF_RULE(NatInduction); FIRESTONE_PROOF_RULE(Finite); FIRESTONE_PROOF_RULE(RUP);
    FIRESTONE_PROOF_RULE(Linear); FIRESTONE_PROOF_RULE(Divisibility); FIRESTONE_PROOF_RULE(FunExt); FIRESTONE_PROOF_RULE(BoolExt); FIRESTONE_PROOF_RULE(QuantCong); FIRESTONE_PROOF_RULE(RAT); FIRESTONE_PROOF_RULE(BitBlastRUP);
#undef FIRESTONE_PROOF_RULE
    }
    throw Error("unknown inference");
}
}
