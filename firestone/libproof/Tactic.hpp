#pragma once
#include "ProofSearch.hpp"
#include <functional>
namespace Firestone::proof {
using Tactic=std::function<std::optional<Certificate>(const Theory&,const Judgment&,const Policy&,Limits)>;
inline Tactic auto_tactic(){
    return [](const Theory& t,const Judgment& j,const Policy& p,Limits l){return ProofSearch(t,l).prove(j,p);};
}
inline Tactic finite_tactic(){
    return [](const Theory& t,const Judgment& j,const Policy& p,Limits l)->std::optional<Certificate>{
        auto cert=certificate(t,{{Rule::Finite,{},certificate_terms(j)}},0,j,l);
        return Kernel().check(t,cert,p,l)?std::optional<Certificate>(std::move(cert)):std::nullopt;
    };
}
inline Tactic bv_decide(){
    return [](const Theory& t,const Judgment& j,const Policy& p,Limits l)->std::optional<Certificate>{
        Budget b(l);t.validate(j,b);auto proof=generate_bitblast(j,b);
        if(!proof)return {};
        auto cert=certificate(t,{{Rule::BitBlastRUP,{},certificate_terms(j),{},std::move(*proof)}},0,j,l);
        return Kernel().check(t,cert,p,l)?std::optional<Certificate>(std::move(cert)):std::nullopt;
    };
}
inline Tactic linear_tactic(std::vector<Integer> weights){
    return [weights=std::move(weights)](const Theory& t,const Judgment& j,const Policy& p,Limits l)->std::optional<Certificate>{
        auto cert=certificate(t,{{Rule::Linear,{},certificate_terms(j),{},{},weights}},0,j,l);
        return Kernel().check(t,cert,p,l)?std::optional<Certificate>(std::move(cert)):std::nullopt;
    };
}
inline std::optional<Certificate> run_tactic(const Tactic& tactic,const Theory& t,const Judgment& j,const Policy& p={},Limits l={}){
    if(!tactic)return {};
    auto cert=tactic(t,j,p,l);
    if(!cert||cert->claim!=j||!Kernel().check(t,*cert,p,l))return {};
    return cert;
}
}
