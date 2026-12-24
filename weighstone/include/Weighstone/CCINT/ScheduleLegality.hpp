#pragma once
#include "DependenceSolver.hpp"

namespace weighstone::ccint {
namespace schedule_detail {
inline void validate(const SymbolicDependences& deps,const std::vector<AffineMap>& schedules){
    if(schedules.size()!=deps.statements)throw std::invalid_argument("schedule statement count");
    for(const auto& schedule:schedules)
        if(schedule.inputs()!=deps.coordinates||schedule.outputs().size()!=schedules.front().outputs().size())
            throw std::invalid_argument("schedule rank/coordinate mismatch");
}
inline ProofResult empty_relation(const Polyhedron& branch,AnalysisBudget budget){
    if(branch.constraints().size()>budget.max_constraints)return {ProofStatus::Unknown,{},"schedule constraint budget"};
    if(branch.is_empty(budget).is_proven()||strengthen_box(branch,budget).is_empty(budget).is_proven())
        return {ProofStatus::Proven,{},"violation relation empty"};
    if(auto p=integer_witness(branch,budget))return {ProofStatus::Refuted,p,"schedule violates an ordered dependence"};
    return {ProofStatus::Unknown,{},"violation relation inconclusive"};
}
inline LinearExpr delta(const DependenceRelation& relation,const std::vector<AffineMap>& schedules,std::size_t axis){
    return rename_affine(schedules.at(relation.target).outputs().at(axis),relation.target_names)-
           rename_affine(schedules.at(relation.source).outputs().at(axis),relation.source_names);
}
}
// Every target timestamp must be strictly after its source. Optional final
// tie-break by original access index is explicit; no timestamp collision
// is silently treated as sequential execution.
inline ProofResult prove_schedule_legal(const SymbolicDependences& deps,const std::vector<AffineMap>& schedules,
                                       bool preserve_statement_order=true,AnalysisBudget budget={}){
    schedule_detail::validate(deps,schedules);
    if(!deps.complete.is_proven())return {ProofStatus::Unknown,{},deps.complete.reason};
    bool unknown=false;
    for(const auto& relation:deps.relations){
        auto prefix=relation.domain;const auto rank=schedules.at(relation.source).outputs().size();
        for(std::size_t i=0;i<rank;++i){
            auto diff=schedule_detail::delta(relation,schedules,i);
            auto earlier=prefix;earlier.add({diff,Relation::less_equal,-1});
            auto proof=schedule_detail::empty_relation(earlier,budget);
            if(proof.status==ProofStatus::Refuted)return proof;
            unknown|=proof.status==ProofStatus::Unknown;
            prefix.add({std::move(diff),Relation::equal,0});
        }
        if(!preserve_statement_order||relation.source>=relation.target){
            auto proof=schedule_detail::empty_relation(prefix,budget);
            if(proof.status==ProofStatus::Refuted)return proof;
            unknown|=proof.status==ProofStatus::Unknown;
        }
    }
    return unknown?ProofResult{ProofStatus::Unknown,{},"unresolved schedule violation"}:
                   ProofResult{ProofStatus::Proven,{},"all dependence violations excluded"};
}
inline ProofResult prove_parallel_schedule_axis(const SymbolicDependences& deps,const std::vector<AffineMap>& schedules,
                                                std::size_t axis,AnalysisBudget budget={}){
    schedule_detail::validate(deps,schedules);
    if(schedules.empty()||axis>=schedules.front().outputs().size())throw std::invalid_argument("parallel schedule axis");
    auto legal=prove_schedule_legal(deps,schedules,true,budget);if(!legal.proven())return legal;
    bool unknown=false;
    for(const auto& relation:deps.relations){
        auto prefix=relation.domain;
        for(std::size_t i=0;i<axis;++i)prefix.add({schedule_detail::delta(relation,schedules,i),Relation::equal,0});
        auto difference=schedule_detail::delta(relation,schedules,axis);
        for(auto bound:{Relation::less_equal,Relation::greater_equal}){
            auto branch=prefix;branch.add({difference,bound,bound==Relation::less_equal?BigInt(-1):BigInt(1)});
            auto proof=schedule_detail::empty_relation(branch,budget);
            if(proof.status==ProofStatus::Refuted)return proof;
            unknown|=proof.status==ProofStatus::Unknown;
        }
    }
    return unknown?ProofResult{ProofStatus::Unknown,{},"parallel dependence unresolved"}:
                   ProofResult{ProofStatus::Proven,{},"no dependence carried by selected axis"};
}
}
