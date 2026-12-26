#pragma once
#include "libproof/LibProof.hpp"
#include <iostream>
using namespace Firestone::proof;
#define CHECK(...) do{if(!(__VA_ARGS__))throw std::runtime_error(std::string("check failed: ")+#__VA_ARGS__+" at "+std::to_string(__LINE__));}while(false)
inline Term bvar(const char* name){return Term::free(name,Type::boolean());}
inline Term ivar(const char* name){return Term::free(name,Type::integer());}
inline Term nvar(const char* name){return Term::free(name,Type::natural());}
inline Certificate make_cert(const Theory& theory,std::vector<ProofNode> nodes,Judgment claim){
    auto root=nodes.size()-1;return certificate(theory,std::move(nodes),root,std::move(claim));
}
inline Theorem verified(const Theory& theory,std::vector<ProofNode> nodes,Judgment claim,const Policy& policy={}){
    auto cert=make_cert(theory,std::move(nodes),std::move(claim));
    auto result=Kernel().check(theory,cert,policy);
    if(!result)throw std::runtime_error(result.diagnostic.message+" at node "+std::to_string(result.diagnostic.node.value_or(999999)));
    auto data=serialize(cert);CHECK(serialize(deserialize(data))==data);
    auto replay=check_serialized(theory,data,policy);CHECK(replay);CHECK(replay.theorem->judgment()==result.theorem->judgment());
    return *result.theorem;
}
inline void rejects(const Theory& theory,std::vector<ProofNode> nodes,Judgment claim,const Policy& policy={}){
    CHECK(!Kernel().check(theory,make_cert(theory,std::move(nodes),std::move(claim)),policy));
}
template<class F> void throws_error(F f){bool threw=false;try{f();}catch(const Error&){threw=true;}CHECK(threw);}
