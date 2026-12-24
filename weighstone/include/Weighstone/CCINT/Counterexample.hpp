#pragma once
#include "IntegerProjection.hpp"

namespace weighstone::ccint {
enum class ProofStatus { Proven, Refuted, Unknown, Unreachable };
struct ProofResult {
    ProofStatus status=ProofStatus::Unknown;
    std::optional<IntegerPoint> witness;
    std::string reason;
    bool proven()const{return status==ProofStatus::Proven;}
};
inline bool satisfies(const LinearConstraint& c,const IntegerPoint& point){
    auto v=c.lhs.eval(point);if(!v)throw std::invalid_argument("missing constraint coordinate");
    switch(c.relation){
    case Relation::less_equal:return *v<=c.rhs;case Relation::equal:return *v==c.rhs;case Relation::greater_equal:return *v>=c.rhs;
    }
    throw std::invalid_argument("invalid linear relation");
}
inline std::vector<LinearConstraint> negate_constraint(const LinearConstraint& c){
    switch(c.relation){
    case Relation::less_equal:return {{c.lhs,Relation::greater_equal,BigInt(c.rhs+1)}};
    case Relation::greater_equal:return {{c.lhs,Relation::less_equal,BigInt(c.rhs-1)}};
    case Relation::equal:return {{c.lhs,Relation::less_equal,BigInt(c.rhs-1)},{c.lhs,Relation::greater_equal,BigInt(c.rhs+1)}};
    }
    throw std::invalid_argument("invalid linear relation");
}
inline std::optional<IntegerPoint> integer_witness(const Polyhedron& domain,AnalysisBudget budget={}){
    IntegerPoint p;for(const auto& v:domain.variables())p[v]=0;
    if(domain.contains(p))return p;
    auto strengthened=strengthen_box(domain,budget);
    const auto box=strengthened.bounding_box();
    for(const auto& v:domain.variables()){const auto&r=box.at(v);if(r.empty())return {};if(r.lower()&&p[v]<*r.lower())p[v]=*r.lower();else if(r.upper()&&p[v]>*r.upper())p[v]=*r.upper();}
    if(domain.contains(p))return p;
    auto points=strengthened.integer_points(budget);
    if(points.complete.is_proven()&&!points.points.empty())return points.points.front();
    return {};
}
inline bool verify_counterexample(const Polyhedron& domain,const LinearConstraint& claim,const IntegerPoint& point){
    domain.validate(claim.lhs);return domain.contains(point)&&!satisfies(claim,point);
}
// Refuted requires an actual feasible counterexample, unlike the legacy
// Verdict's all-false meaning. Unreachable requires an emptiness proof.
inline ProofResult prove_universal(const Polyhedron& domain,const LinearConstraint& claim,AnalysisBudget budget={}){
    domain.validate(claim.lhs);
    if(domain.is_empty(budget).is_proven()||strengthen_box(domain,budget).is_empty(budget).is_proven())
        return {ProofStatus::Unreachable,{},"empty integer domain"};
    bool all_empty=true;
    for(const auto& negated:negate_constraint(claim)){
        auto branch=domain;branch.add(negated);
        if(branch.is_empty(budget).is_proven()||strengthen_box(branch,budget).is_empty(budget).is_proven())continue;
        all_empty=false;
        if(auto witness=integer_witness(branch,budget);witness&&verify_counterexample(domain,claim,*witness))
            return {ProofStatus::Refuted,std::move(witness),"feasible counterexample"};
    }
    if(all_empty)return {ProofStatus::Proven,{},"all negated branches are empty"};
    return {ProofStatus::Unknown,{},"neither proof nor concrete counterexample established"};
}
}
