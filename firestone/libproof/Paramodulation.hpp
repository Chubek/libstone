#pragma once
#include "ProofSearch.hpp"
namespace Firestone::proof {
using Position=std::vector<std::size_t>;
inline Term replace_at(const Term& head,const Position& path,std::size_t i,const Term& old,const Term& replacement,Budget& budget){
    budget.tick();budget.depth(i+1);
    if(i==path.size()){require(head==old,"rewrite endpoint mismatch");require(old.type()==replacement.type(),"rewrite type mismatch");return replacement;}
    // This first-order rewrite operation does not descend under binders.
    require(!is_binder(head.op())&&path[i]<head.args().size(),"invalid rewrite path");
    auto children=head.args();children[path[i]]=replace_at(children[path[i]],path,i+1,old,replacement,budget);
    return rebuild(head,std::move(children));
}
// Paramodulation into a single proposition occurrence via a typed equality
// certificate and Leibniz substitution. Both input facts are assumptions.
inline Certificate paramodulate(const Theory& theory,const Term& equation,const Term& proposition,
                                const Position& position,bool reverse=false,Limits limits={}){
    Budget b(limits);theory.proposition(equation,b);theory.proposition(proposition,b);
    require(equation.op()==Op::Equal,"paramodulation requires equality");
    const auto& from=equation.args()[reverse?1:0];const auto& to=equation.args()[reverse?0:1];
    Judgment j{{equation,proposition},proposition};
    auto v=fresh_variable(j,from.type(),b);
    auto body=replace_at(proposition,position,0,from,v,b),rewritten=replace_at(proposition,position,0,from,to,b);
    auto predicate=abstract(Op::Lambda,v,body,b);ProofBuilder pb;
    auto eq=pb.add({Rule::Assume,{}, {equation}});
    if(reverse)eq=pb.add({Rule::Sym,{eq}});
    auto fact=pb.add({Rule::Assume,{}, {proposition}});
    auto root=pb.add({Rule::EqSubst,{eq,fact},{predicate}});j.conclusion=rewritten;
    return certificate(theory,pb.release(),root,j,limits);
}
}
