#pragma once
#include "Linear.hpp"
#include "Recurrence.hpp"
#include "IntegerSemantics.hpp"

namespace weighstone::ccint {
// Affine in a distinguished iteration ordinal. The initial value may
// depend on loop-invariant parameters, but the step is a concrete integer.
struct ScalarEvolution {
    LinearExpr initial;
    BigInt step;
    LinearExpr expression(const std::string& ordinal)const{
        if(initial.terms().contains(ordinal))throw std::invalid_argument("ordinal conflicts with invariant");
        return initial+LinearExpr::variable(ordinal,step);
    }
    std::optional<BigInt> at(const std::map<std::string,BigInt>& parameters,const BigInt& n)const{
        if(n<0)throw std::invalid_argument("negative ordinal");
        auto base=initial.eval(parameters);if(!base)return {};return BigInt(*base+step*n);
    }
    Interval range(const VariableRanges& parameters,const Interval& ordinals)const{
        auto nonnegative=ordinals.meet(Interval::lower_bounded(0));
        return initial.range(parameters).add(nonnegative.scale(step));
    }
    ScalarEvolution add(const ScalarEvolution& b)const{return {initial+b.initial,BigInt(step+b.step)};}
    ScalarEvolution sub(const ScalarEvolution& b)const{return {initial-b.initial,BigInt(step-b.step)};}
    ScalarEvolution scale(const BigInt& k)const{return {initial.scale(k),BigInt(step*k)};}
};
inline bool recurrence_representable(const ScalarEvolution& evolution,const VariableRanges& parameters,
                                     const Interval& ordinals,const IntegerSemantics& semantics){
    auto r=evolution.range(parameters,ordinals);
    return r.empty()||(r.lower()&&r.upper()&&semantics.fits(*r.lower())&&semantics.fits(*r.upper()));
}
}
