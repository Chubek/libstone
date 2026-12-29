#pragma once
#include "../Inductives/Inductive.hpp"

namespace Henpeck::extraction {
namespace dt = Firestone::proof::dtt;
namespace ind = Henpeck::inductive;
using ind::Budget;
using ind::Limits;
using ind::Expr;
using ind::Kind;
using ind::require;
using ind::bounded;

// Extract only from checked constructive terms. Classical HOL existence
// certificates are not accepted by either overload.
struct NatWitness {
    std::uint64_t value;
    std::string proof; // original certificate, not a mere witness hash
};
inline std::uint64_t read_nat(Expr value,Budget& b){
    std::uint64_t n=0;
    while(value.kind()==Kind::Succ){
        b.tick(); bounded(n<std::numeric_limits<std::uint64_t>::max(),"natural witness overflow");
        ++n; value=value.args()[0];
    }
    require(value.kind()==Kind::Zero,"not a closed canonical natural");
    return n;
}
inline Expr encode_nat(std::uint64_t n,Budget& b){
    bounded(n<Firestone::proof::structural_depth,"natural input structural limit");
    auto result=dt::zero();
    while(n){ b.tick();result=dt::succ(result);--n; }
    return result;
}
inline NatWitness natural_witness(const dt::CheckedTerm& t,Limits l={}){
    Budget b(l);
    auto type=dt::normalize(t.type(),b);
    require(type.kind()==Kind::Sigma&&type.args()[0]==dt::nat(),"expected constructive Sigma over Nat");
    auto value=dt::normalize(Expr::make(Kind::First,{t.term()}),b);
    return {read_nat(value,b),dt::serialize(t.term(),t.type(),l)};
}
inline NatWitness natural_witness(const ind::CheckedTerm& t,Limits l={}){
    Budget b(l);
    auto type=ind::normalize(t.signature(),t.type(),b);
    require(type.kind()==Kind::Sigma&&type.args()[0]==dt::nat(),"expected constructive Sigma over Nat");
    auto value=ind::normalize(t.signature(),Expr::make(Kind::First,{t.term()}),b);
    return {read_nat(value,b),ind::serialize(t,l)};
}
inline bool verify(const NatWitness& w,Limits l={}){
    try{
        if(w.proof.compare(0,5,"FHI1;")==0){
            auto r=ind::check_serialized(w.proof,l);
            return r&&natural_witness(*r.checked,l).value==w.value;
        }
        auto r=dt::check_serialized(w.proof,l);
        return r&&natural_witness(*r.checked,l).value==w.value;
    }catch(const std::exception&){return false;}
}

// Executable extraction of the computational fragment Nat -> Nat. Every
// application is checked in its own foundation and returns a replayable output
// identity certificate linking the source application to the computed result.
struct Computation {
    std::uint64_t value;
    std::string equality_proof;
};
inline Computation compute(const dt::CheckedTerm& t,std::uint64_t input,Limits l={}){
    Budget b(l);
    auto type=dt::normalize(t.type(),b);
    require(type==dt::pi(dt::nat(),dt::nat()),"expected Nat -> Nat");
    auto applied=dt::app(t.term(),encode_nat(input,b));
    auto value=dt::normalize(applied,b);
    auto result=dt::Checker().check_with_budget(dt::refl(dt::nat(),value),dt::id(dt::nat(),applied,value),b);
    if(!result)throw ind::Error(result.diagnostic.message,result.diagnostic.status);
    return {read_nat(value,b),dt::serialize(result.checked->term(),result.checked->type(),l)};
}
inline Computation compute(const ind::CheckedTerm& t,std::uint64_t input,Limits l={}){
    Budget b(l);
    auto type=ind::normalize(t.signature(),t.type(),b);
    require(type==dt::pi(dt::nat(),dt::nat()),"expected Nat -> Nat");
    auto applied=dt::app(t.term(),encode_nat(input,b));
    auto value=ind::normalize(t.signature(),applied,b);
    auto result=ind::Checker(t.signature()).check_with_budget(dt::refl(dt::nat(),value),dt::id(dt::nat(),applied,value),b);
    if(!result)throw ind::Error(result.diagnostic.message,result.diagnostic.status);
    return {read_nat(value,b),ind::serialize(*result.checked,l)};
}
// Replay against the caller's exact source function, input and claimed
// numerical result, rather than accepting an unrelated equality proof.
inline bool verify(const dt::CheckedTerm& t,std::uint64_t input,const Computation& c,Limits l={}){
    try{
        Budget b(l);
        auto claim=dt::id(dt::nat(),dt::app(t.term(),encode_nat(input,b)),encode_nat(c.value,b));
        auto r=dt::check_serialized(c.equality_proof,l);
        return r&&r.checked->type()==claim;
    }catch(const std::exception&){return false;}
}
inline bool verify(const ind::CheckedTerm& t,std::uint64_t input,const Computation& c,Limits l={}){
    try{
        Budget b(l);
        auto claim=dt::id(dt::nat(),dt::app(t.term(),encode_nat(input,b)),encode_nat(c.value,b));
        auto r=ind::check_serialized_for(t.signature(),c.equality_proof,l);
        return r&&r.checked->type()==claim;
    }catch(const std::exception&){return false;}
}

}
