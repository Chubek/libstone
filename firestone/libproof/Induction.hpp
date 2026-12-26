#pragma once
#include "ProofSearch.hpp"
namespace Firestone::proof {
// Construct natural induction from independently replayable base and step
// proofs. The kernel checks the motive and exact quantified step.
inline Certificate induction(const Theory& theory,const Term& predicate,const Term& variable,
                             const Certificate& base,const Certificate& step,
                             const Policy& policy={},Limits limits={}){
    require(bool(Kernel().check(theory,base,policy,limits))&&bool(Kernel().check(theory,step,policy,limits)),"invalid induction premises");
    Budget budget(limits);
    auto nodes=base.nodes;auto offset=nodes.size();
    bounded(offset<limits.nodes&&step.nodes.size()<limits.nodes-offset,"induction proof size");
    for(auto n:step.nodes){for(auto& p:n.premises)p+=offset;nodes.push_back(std::move(n));}
    nodes.emplace_back(Rule::NatInduction,std::vector<ProofId>{base.root,offset+step.root},std::vector<Term>{predicate,variable});
    auto claim=Judgment{merge(base.claim.assumptions,step.claim.assumptions),abstract(Op::Forall,variable,instantiate(predicate,variable,budget),budget)};
    auto root=nodes.size()-1;auto cert=certificate(theory,std::move(nodes),root,std::move(claim),limits);
    require(bool(Kernel().check(theory,cert,policy,limits)),"induction replay failed");
    return cert;
}
}
