#pragma once
#include "Counterexample.hpp"
#include "IntegerLattice.hpp"
#include <memory>
#include <functional>

namespace weighstone::ccint {
enum class Truth { True, False, Unknown };
enum class FormulaKind { constraint, divisible, conjunction, disjunction, negation, exists, forall };
struct PresburgerFormula {
    FormulaKind kind=FormulaKind::conjunction;
    std::optional<LinearConstraint> atom;
    LinearExpr expression;
    BigInt modulus=1;
    std::string variable;
    Interval bounds;
    std::vector<PresburgerFormula> children;
    static PresburgerFormula linear(LinearConstraint c){PresburgerFormula f;f.kind=FormulaKind::constraint;f.atom=std::move(c);return f;}
    static PresburgerFormula divisible(LinearExpr e,BigInt m){
        if(m<=0)throw std::invalid_argument("divisibility modulus");
        PresburgerFormula f;f.kind=FormulaKind::divisible;f.expression=std::move(e);f.modulus=std::move(m);return f;
    }
    static PresburgerFormula all(std::vector<PresburgerFormula> children){PresburgerFormula f;f.children=std::move(children);return f;}
    static PresburgerFormula any(std::vector<PresburgerFormula> children){auto f=all(std::move(children));f.kind=FormulaKind::disjunction;return f;}
    static PresburgerFormula negate(PresburgerFormula child){auto f=all({std::move(child)});f.kind=FormulaKind::negation;return f;}
    static PresburgerFormula quantified(std::string variable,Interval bounds,PresburgerFormula body,bool universal=false){
        if(variable.empty())throw std::invalid_argument("empty quantified variable");
        auto f=all({std::move(body)});f.kind=universal?FormulaKind::forall:FormulaKind::exists;f.variable=std::move(variable);f.bounds=std::move(bounds);return f;
    }
};
struct PresburgerBudget {std::size_t max_steps=100000,max_depth=128;};
struct PresburgerResult {Truth truth=Truth::Unknown;std::size_t steps=0;std::string reason;};
// A backend is an explicit trusted decision provider for general unbounded
// Presburger formulas. The core never treats unavailable/unknown as true.
using PresburgerBackend=std::function<Truth(const PresburgerFormula&,const IntegerPoint&)>;
inline PresburgerResult decide_presburger(const PresburgerFormula& formula,IntegerPoint parameters={},PresburgerBudget budget={},PresburgerBackend backend={}){
    PresburgerResult out;
    bool limited=false;
    std::function<Truth(const PresburgerFormula&,std::size_t)> visit;
    visit=[&](const PresburgerFormula& f,std::size_t depth)->Truth{
        if(depth>budget.max_depth||out.steps>=budget.max_steps){limited=true;return Truth::Unknown;}
        ++out.steps;
        switch(f.kind){
        case FormulaKind::constraint:
            if(!f.atom)throw std::invalid_argument("missing Presburger atom");
            if(!f.atom->lhs.eval(parameters))return Truth::Unknown;
            return satisfies(*f.atom,parameters)?Truth::True:Truth::False;
        case FormulaKind::divisible:{
            auto value=f.expression.eval(parameters);if(!value)return Truth::Unknown;
            if(f.modulus<=0)throw std::invalid_argument("divisibility modulus");
            return *value%f.modulus==0?Truth::True:Truth::False;}
        case FormulaKind::conjunction:case FormulaKind::disjunction:{
            const bool all=f.kind==FormulaKind::conjunction;bool unknown=false;
            for(const auto& c:f.children){
                auto t=visit(c,depth+1);
                if((all&&t==Truth::False)||(!all&&t==Truth::True))return t;
                unknown|=t==Truth::Unknown;if(limited)return Truth::Unknown;
            }
            return unknown?Truth::Unknown:all?Truth::True:Truth::False;}
        case FormulaKind::negation:{
            if(f.children.size()!=1)throw std::invalid_argument("negation arity");
            auto t=visit(f.children.front(),depth+1);return t==Truth::Unknown?t:t==Truth::True?Truth::False:Truth::True;}
        case FormulaKind::exists:case FormulaKind::forall:{
            if(f.children.size()!=1||f.variable.empty())throw std::invalid_argument("quantifier shape");
            const bool all=f.kind==FormulaKind::forall;
            if(f.bounds.empty())return all?Truth::True:Truth::False;
            auto old=parameters.find(f.variable);std::optional<BigInt> saved;if(old!=parameters.end())saved=old->second;
            auto restore=[&]{if(saved)parameters[f.variable]=*saved;else parameters.erase(f.variable);};
            if(!f.bounds.lower()||!f.bounds.upper()){
                // Quantifier-free single-variable elimination: atomic inequalities
                // can change truth only at their rational roots. Divisibility is
                // periodic with period modulus/gcd(coefficient,modulus). Partition
                // at roots, then inspect one complete residue period per region.
                // All other coordinates must have concrete parameter bindings.
                std::set<BigInt> cuts;
                BigInt period=1;
                parameters[f.variable]=0;
                std::function<bool(const PresburgerFormula&,std::size_t)> collect;
                collect=[&](const PresburgerFormula& term,std::size_t d){
                    if(d>budget.max_depth||out.steps>=budget.max_steps){limited=true;return false;}
                    ++out.steps;
                    if(term.kind==FormulaKind::constraint){
                        if(!term.atom)throw std::invalid_argument("missing Presburger atom");
                        auto base=term.atom->lhs.eval(parameters);if(!base)return false;
                        auto a=projection_detail::coefficient(term.atom->lhs,f.variable);
                        if(a!=0){auto cut=floor_div(term.atom->rhs-*base,a);cuts.insert(cut);cuts.insert(BigInt(cut+1));}
                        return true;
                    }
                    if(term.kind==FormulaKind::divisible){
                        if(term.modulus<=0)throw std::invalid_argument("divisibility modulus");
                        if(!term.expression.eval(parameters))return false;
                        auto a=projection_detail::coefficient(term.expression,f.variable);
                        period=lcm(period,BigInt(term.modulus/gcd(a,term.modulus)));return true;
                    }
                    if(term.kind==FormulaKind::exists||term.kind==FormulaKind::forall)return false;
                    if(term.kind==FormulaKind::negation&&term.children.size()!=1)throw std::invalid_argument("negation arity");
                    for(const auto& child:term.children)if(!collect(child,d+1))return false;
                    return true;
                };
                if(!collect(f.children.front(),depth+1)){
                    restore();
                    if(limited||!backend)return Truth::Unknown;
                    try{auto truth=backend(f,parameters);return truth==Truth::True||truth==Truth::False?truth:Truth::Unknown;}
                    catch(...){return Truth::Unknown;}
                }
                std::vector<Interval> regions;
                std::optional<BigInt> previous;
                for(const auto& cut:cuts){
                    auto region=previous?Interval(*previous,BigInt(cut-1)):Interval::upper_bounded(cut-1);
                    regions.push_back(region.meet(f.bounds));previous=cut;
                }
                regions.push_back((previous?Interval::lower_bounded(*previous):Interval{}).meet(f.bounds));
                bool unknown=false;
                for(const auto& region:regions)if(!region.empty()){
                    BigInt begin=region.lower()?*region.lower():region.upper()?BigInt(*region.upper()-period+1):BigInt(0);
                    BigInt count=period;
                    if(region.lower()&&region.upper())count=std::min(period,BigInt(*region.upper()-*region.lower()+1));
                    for(BigInt offset=0;offset<count;++offset){
                        parameters[f.variable]=begin+offset;
                        const auto t=visit(f.children.front(),depth+1);
                        if((all&&t==Truth::False)||(!all&&t==Truth::True)){restore();return t;}
                        unknown|=t==Truth::Unknown;
                        if(limited){restore();return Truth::Unknown;}
                    }
                }
                restore();return unknown?Truth::Unknown:all?Truth::True:Truth::False;
            }
            bool unknown=false;
            for(BigInt x=*f.bounds.lower();x<=*f.bounds.upper();++x){
                parameters[f.variable]=x;auto t=visit(f.children.front(),depth+1);
                if((all&&t==Truth::False)||(!all&&t==Truth::True)){restore();return t;}
                unknown|=t==Truth::Unknown;if(limited){restore();return Truth::Unknown;}
            }
            restore();return unknown?Truth::Unknown:all?Truth::True:Truth::False;}
        }
        throw std::invalid_argument("invalid Presburger kind");
    };
    out.truth=visit(formula,0);out.reason=limited?"quantifier evaluation budget exhausted":
        out.truth==Truth::Unknown?"inconclusive or unbounded quantifier":"decided by finite evaluation, periodic single-variable elimination or supplied backend";
    return out;
}
// Existential conjunction of arbitrary affine integer constraints: exact
// emptiness proof or checked feasible witness; otherwise Unknown.
struct AffineExistenceResult{Truth truth;std::optional<IntegerPoint> witness;std::string reason;};
inline AffineExistenceResult decide_affine_exists(const Polyhedron& domain,AnalysisBudget budget={}){
    IntegerRows equalities;std::vector<BigInt> rhs;
    for(const auto& c:domain.constraints())if(c.relation==Relation::equal){
        std::vector<BigInt> row;for(const auto& v:domain.variables())row.push_back(projection_detail::coefficient(c.lhs,v));
        equalities.push_back(std::move(row));rhs.push_back(c.rhs-c.lhs.constant());
    }
    if(!equalities.empty()){
        auto solved=solve_integer_system(equalities,rhs,{budget.max_constraints,128,65536},domain.variables().size());
        if(solved.status==IntegerSystemStatus::inconsistent)return {Truth::False,{},"integer equality lattice inconsistent"};
        if(solved.status==IntegerSystemStatus::solved){
            IntegerPoint point;for(std::size_t i=0;i<domain.variables().size();++i)point.emplace(domain.variables()[i],solved.particular[i]);
            if(domain.contains(point))return {Truth::True,point,"integer lattice witness"};
        }
    }
    if(domain.is_empty(budget).is_proven()||strengthen_box(domain,budget).is_empty(budget).is_proven())
        return {Truth::False,{},"affine constraints infeasible"};
    if(auto p=integer_witness(domain,budget))return {Truth::True,p,"integer witness"};
    return {Truth::Unknown,{},"affine feasibility inconclusive"};
}
}
