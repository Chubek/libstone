#pragma once
#include "ScalarEvolution.hpp"
#include "InductionVariable.hpp"

namespace weighstone::ccint {
enum class LoopComparison { less, less_equal, greater, greater_equal, not_equal, equal };
enum class TripStatus { finite, nonterminating, unknown };
struct TripCount {TripStatus status=TripStatus::unknown;std::optional<BigInt> iterations;std::string reason;};
inline TripCount exact_trip_count(const BigInt& start,const BigInt& step,const BigInt& bound,LoopComparison comparison){
    AffineRecurrence r{start,step};std::optional<BigInt> n;
    switch(comparison){
    case LoopComparison::less:n=r.trip_count_less_than(bound);break;
    case LoopComparison::less_equal:n=r.trip_count_less_equal(bound);break;
    case LoopComparison::greater:n=r.trip_count_greater_than(bound);break;
    case LoopComparison::greater_equal:n=r.trip_count_greater_equal(bound);break;
    case LoopComparison::not_equal:{
        if(start==bound)n=0;
        else if(step!=0&&((bound-start)%step)==0&&(bound-start)/step>0)n=(bound-start)/step;
        break;}
    case LoopComparison::equal:
        if(start!=bound)n=0;else if(step!=0)n=1;break;
    }
    return n?TripCount{TripStatus::finite,n,"exact mathematical trip count"}:
             TripCount{TripStatus::nonterminating,{},"mathematical recurrence never exits"};
}
struct TripCountFormula {
    ScalarEvolution evolution;
    LinearExpr bound;
    LoopComparison comparison;
    TripCount evaluate(const std::map<std::string,BigInt>& parameters)const{
        auto s=evolution.initial.eval(parameters),b=bound.eval(parameters);
        if(!s||!b)return {TripStatus::unknown,{},"missing invariant value"};
        return exact_trip_count(*s,evolution.step,*b,comparison);
    }
    // Monotonic inequality guards admit a conservative count interval.
    // Equality/inequality guards are not approximated by a monotone formula.
    Interval range(const VariableRanges& parameters)const{
        if(comparison==LoopComparison::equal||comparison==LoopComparison::not_equal)return Interval::lower_bounded(0);
        const bool increasing=comparison==LoopComparison::less||comparison==LoopComparison::less_equal;
        BigInt step=increasing?evolution.step:BigInt(-evolution.step);
        auto delta=(increasing?bound-evolution.initial:evolution.initial-bound).range(parameters);
        if(delta.empty())return Interval::bottom();
        if(comparison==LoopComparison::less_equal||comparison==LoopComparison::greater_equal)delta=delta.add(Interval::point(1));
        if(delta.upper()&&*delta.upper()<=0)return Interval::point(0);
        if(step<=0)return Interval::lower_bounded(0);
        auto count=[&](const BigInt& x){return x<=0?BigInt(0):ceil_div(x,step);};
        auto lo=delta.lower()?count(*delta.lower()):BigInt(0);
        return delta.upper()?Interval(lo,count(*delta.upper())):Interval::lower_bounded(lo);
    }
};
// A machine recurrence may wrap or trap before the mathematical exit.
// Include the final update (ordinal n), not just body iterations.
inline TripCount machine_trip_count(const InductionVariable& iv,const BigInt& bound,LoopComparison comparison,
                                   const std::map<std::string,BigInt>& parameters){
    auto start=iv.evolution.initial.eval(parameters);if(!start)return {TripStatus::unknown,{},"missing initial value"};
    if(iv.semantics&&(!iv.semantics->fits(*start)||!iv.semantics->fits(bound)))return {TripStatus::unknown,{},"machine operands out of range"};
    auto result=exact_trip_count(*start,iv.evolution.step,bound,comparison);
    if(!iv.semantics)return result;
    if(result.status!=TripStatus::finite)return {TripStatus::unknown,{},"machine recurrence may differ from mathematical nontermination"};
    VariableRanges ranges;for(const auto&[v,x]:parameters)ranges.emplace(v,Interval::point(x));
    if(!prove_induction_valid(iv,ranges,*result.iterations))return {TripStatus::unknown,{},"machine update may overflow"};
    return result;
}
}
