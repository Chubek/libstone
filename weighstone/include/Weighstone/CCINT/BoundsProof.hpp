#pragma once
#include "Counterexample.hpp"
#include "Affine.hpp"

namespace weighstone::ccint {
struct BoundsProof {ProofStatus status=ProofStatus::Unknown;std::vector<ProofResult> obligations;};
inline BoundsProof prove_index_bounds(const Polyhedron& domain,const AffineMap& indices,
                                      const std::vector<LinearExpr>& extents,AnalysisBudget budget={}){
    if(indices.inputs()!=domain.variables()||indices.outputs().size()!=extents.size())throw std::invalid_argument("bounds proof rank");
    BoundsProof out;
    if(domain.is_empty(budget).is_proven()){out.status=ProofStatus::Unreachable;return out;}
    out.status=ProofStatus::Proven;
    for(std::size_t i=0;i<extents.size();++i){
        domain.validate(extents[i]);const auto& index=indices.outputs()[i];
        out.obligations.push_back(prove_universal(domain,{index,Relation::greater_equal,0},budget));
        out.obligations.push_back(prove_universal(domain,{index-extents[i],Relation::less_equal,-1},budget));
    }
    for(const auto&r:out.obligations){
        if(r.status==ProofStatus::Refuted){out.status=ProofStatus::Refuted;break;}
        if(r.status==ProofStatus::Unknown)out.status=ProofStatus::Unknown;
        else if(r.status==ProofStatus::Unreachable&&out.status==ProofStatus::Proven)out.status=ProofStatus::Unreachable;
    }
    return out;
}
// Byte offset, nonnegative access length and allocation extent, all exact
// affine mathematical expressions. Physical object identity, permission and
// lifetime remain caller-owned; this only proves numerical containment.
inline BoundsProof prove_byte_bounds(const Polyhedron& domain,const LinearExpr& offset,const LinearExpr& length,
                                     const LinearExpr& allocation,AnalysisBudget budget={}){
    BoundsProof out;out.status=ProofStatus::Proven;
    out.obligations={prove_universal(domain,{offset,Relation::greater_equal,0},budget),
        prove_universal(domain,{length,Relation::greater_equal,0},budget),
        prove_universal(domain,{offset+length-allocation,Relation::less_equal,0},budget)};
    for(const auto&r:out.obligations){
        if(r.status==ProofStatus::Refuted){out.status=ProofStatus::Refuted;break;}
        if(r.status==ProofStatus::Unknown)out.status=ProofStatus::Unknown;
        else if(r.status==ProofStatus::Unreachable&&out.status==ProofStatus::Proven)out.status=ProofStatus::Unreachable;
    }
    return out;
}
}
