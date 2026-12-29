#pragma once
#include "Exhaustive.hpp"

namespace henpeck::algorithms::synthesis {
// HSE1 stores only evidence. Replay always takes the independently supplied
// theory and original Query, as FSP1 alone does not bind grammar membership.
inline std::string serialize_exhaustive(const ExhaustiveEvidence& e,p::Limits limits={}){
    std::string out="HSE1;";
    p::wire::num(out,static_cast<unsigned>(e.verdict));
    p::wire::num(out,e.height);
    p::wire::num(out,e.entire_grammar?1:0);
    p::require(bool(e.candidate)==bool(e.proof),"incomplete optimum evidence");
    p::wire::num(out,e.candidate?1:0);
    if(e.candidate){
        p::wire::emit_term(out,*e.candidate);
        p::field(out,p::serialize(*e.proof,limits));
    }
    p::bounded(e.refutations.size()<=limits.nodes,"refutation count limit");
    p::wire::num(out,e.refutations.size());
    p::wire::check_size(out,limits);
    for(const auto& [term,values]:e.refutations){
        p::wire::emit_term(out,term);
        p::bounded(values.size()<=limits.nodes,"valuation count limit");
        p::wire::num(out,values.size());
        for(const auto& [v,n]:values){
            p::wire::emit_term(out,v);
            p::bounded(n.bit_length()<=limits.bits,"valuation bit limit");
            p::field(out,n.to_string());
            p::wire::check_size(out,limits);
        }
        p::wire::check_size(out,limits);
    }
    return out;
}
inline ExhaustiveEvidence deserialize_exhaustive(std::string_view input,p::Limits limits={}){
    p::Budget b(limits);
    p::bounded(input.size()<=limits.bytes,"exhaustion evidence byte limit");
    p::require(input.substr(0,5)=="HSE1;","invalid exhaustion magic");
    p::wire::Reader r(input.substr(5),b);
    ExhaustiveEvidence e;
    auto verdict=r.number(';');
    p::require(verdict<=static_cast<unsigned>(ExhaustiveVerdict::MinimumHeight),"invalid exhaustion verdict");
    e.verdict=static_cast<ExhaustiveVerdict>(verdict);
    e.height=r.number(';');
    auto finite=r.number(';'),has=r.number(';');
    p::require(finite<=1&&has<=1,"invalid exhaustion flag");
    e.entire_grammar=finite!=0;
    if(has){
        e.candidate=p::wire::term(r.take(),b);
        auto local=limits;local.steps-=b.used();
        auto proof=r.take();
        e.proof=p::deserialize(proof,local);
    }
    auto count=r.count();
    for(std::size_t i=0;i<count;++i){
        auto term=p::wire::term(r.take(),b);
        p::Values values;
        auto n=r.count();
        for(std::size_t j=0;j<n;++j){
            auto v=p::wire::term(r.take(),b);
            auto value=p::wire::integer(r.take(),b);
            p::require(values.emplace(std::move(v),std::move(value)).second,"duplicate valuation variable");
        }
        p::require(e.refutations.emplace(std::move(term),std::move(values)).second,"duplicate refutation");
    }
    r.end();
    p::require(serialize_exhaustive(e,limits)==input,"noncanonical exhaustion evidence");
    return e;
}
inline p::Diagnostic replay_exhaustive(const p::Theory& t,const Query& q,std::string_view bytes,
                                       const p::Policy& policy={},p::Limits limits={}){
    try{return check_exhaustive(t,q,deserialize_exhaustive(bytes,limits),policy,limits);}
    catch(const p::Error& e){return {e.status(),e.what(),{}};}
    catch(const std::bad_alloc&){return {p::Status::ResourceLimit,"allocation failure",{}};}
}
}
