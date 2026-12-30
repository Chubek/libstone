#include "../../Extraction/ProofGen/Synthesis.hpp"
#include <iostream>
using namespace Henpeck::proofgen;
namespace p=Firestone::proof;
int main() {
    const std::string source=R"(
(set-logic ALL)
(synth-fun f ((a Bool)) Bool ((B Bool (a false (not B)))))
(synth-fun g ((b Bool)) Bool ((B Bool (b false (not B)))))
(declare-var x Bool)
(constraint (= (f x) (not x)))
(constraint (= (g (f x)) x))
(check-synth)
)";
    auto out=synthesize_joint(source,2);
    require(out.artifact.has_value(),out.diagnostic.message.c_str());
    const auto& a=*out.artifact;
    require(a.program.functions.size()==2,"joint target count");
    require(a.program.entry=="f"&&a.program.functions[1].name=="g","joint target names");
    for(const auto& f:a.program.functions)require(f.body==primitive("not",bool_type(),{variable("p0",bool_type())}),"wrong synthesized body");
    require(replay_synthesis(source,2,a),"valid synthesis rejected");
    auto wire=serialize_synthesis(a);
    require(load_synthesis(wire,source,2).program==a.program,"wire replay mismatch");
    require(!replay_synthesis(source+" ",2,a),"wrong source accepted");
    require(!replay_synthesis(source,1,a),"wrong height accepted");
    auto cost=SynthesisCost{}; cost.default_weight=2;
    require(!replay_synthesis(source,2,a,cost),"wrong objective accepted");
    auto bad=a; bad.evidence+="x";
    require(!replay_synthesis(source,2,bad),"invalid evidence accepted");
    bad=a;bad.program.functions[0].body=boolean(false);
    require(!replay_synthesis(source,2,bad),"tampered executable accepted");
    bad=a;bad.plan+="x";
    require(!replay_synthesis(source,2,bad),"tampered plan accepted");
    bad=a;bad.problem+="x";
    require(!replay_synthesis(source,2,bad),"tampered problem accepted");
    bool rejected=false;
    try{(void)load_synthesis(wire+"x",source,2);}catch(const Error&){rejected=true;}
    require(rejected,"wire trailing bytes accepted");
    require(!synthesize_joint(source,1).artifact,"infeasible grammar generated code");
    auto custom=synthesize_joint(source,2,cost);
    require(custom.artifact&&replay_synthesis(source,2,*custom.artifact,cost),"custom objective failed");
    require(!replay_synthesis(source,2,*custom.artifact),"custom objective confused with default");
    // General HOL plan (no SyGuS parser), genuine BV64 operations and exact query.
    namespace g=henpeck::algorithms::synthesis::general;
    auto bv=p::Type::bits(64);auto zero=p::Term::number(p::Integer(0),bv),max=p::Term::number(p::Integer("18446744073709551615"),bv);
    auto result=p::Term::free("r",bv);
    auto body=p::Term::apply(p::Op::BvNot,{zero});
    g::Plan plan(p::Theory{},{{{"complement","Word",{},{{"Word",bv,{{body,{}}}}}}}},1);
    g::Problem problem{{},{{0,result,{}}},{{},p::Term::apply(p::Op::Equal,{result,max})}};
    auto general=synthesize_general(plan,problem);
    require(general.artifact.has_value(),general.diagnostic.message.c_str());
    const auto& ga=*general.artifact;
    require(replay_general(plan,problem,ga),"general HOL replay failed");
    require(load_general_synthesis(serialize_synthesis(ga),plan,problem).program==ga.program,"general bundle replay failed");
    require(ga.program.functions.front().body.type==bv64_type(),"incorrect bitvector result type");
    auto unrelated=problem; unrelated.specification.conclusion=p::Term::truth(true);
    require(!replay_general(plan,unrelated,ga),"general query mismatch accepted");
    auto unsupported=synthesize_joint(R"(
(set-logic BV)
(synth-fun f () (_ BitVec 8) ((B (_ BitVec 8) (#x00))))
(constraint (= (f) #x00))
(check-synth)
)",1);
    require(!unsupported.artifact,"unsupported 8-bit execution representation accepted");
    Limits tiny;tiny.bytes=3;
    bool limited=false;
    try{(void)serialize_synthesis(a,tiny);}catch(const Error& e){limited=e.status()==Status::ResourceLimit;}
    require(limited,"tiny serialization limit ignored");
    std::cout<<"checked joint SyGuS synthesis and adversarial replay passed\n";
}
