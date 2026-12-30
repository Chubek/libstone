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
    const auto infeasible=synthesize_joint(source,1);
    require(infeasible.diagnostic.status==Status::Unknown&&!infeasible.artifact&&infeasible.bounded_exhaustion,
            "checked bounded infeasibility was not distinguished from executable synthesis");
    namespace g=henpeck::algorithms::synthesis::general;
    auto joint=g::parse_joint_sygus(source);
    g::Plan shallow(p::Theory{},joint.domain,1);
    const auto& exhaustion=*infeasible.bounded_exhaustion;
    require(replay_bounded_exhaustion(shallow,joint.problem,exhaustion).status==Status::Checked,
            "bounded refutation evidence did not replay");
    auto satisfiable=joint.problem;satisfiable.specification.conclusion=p::Term::truth(true);
    require(replay_bounded_exhaustion(shallow,satisfiable,exhaustion).status!=Status::Checked,
            "bounded refutations were accepted for a satisfiable query");
    auto tampered_exhaustion=exhaustion;tampered_exhaustion.evidence=a.evidence;
    require(replay_bounded_exhaustion(shallow,joint.problem,tampered_exhaustion).status==Status::Error,
            "executable evidence was accepted as an exhaustion proof");
    g::Plan joint_plan(p::Theory{},joint.domain,2);
    require(!replay_general(joint_plan,joint.problem,a),"source-bearing artifact accepted by source-free replay");
    auto custom=synthesize_joint(source,2,cost);
    require(custom.artifact&&replay_synthesis(source,2,*custom.artifact,cost),"custom objective failed");
    require(!replay_synthesis(source,2,*custom.artifact),"custom objective confused with default");
    // General HOL plan (no SyGuS parser), genuine BV64 operations and exact query.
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
    SynthesisStrategy strategy;
    strategy.verifiers={[](const p::Theory& theory,const p::Judgment&,const p::Policy&,Limits limits) {
        return p::auto_tactic()(theory,{{},p::Term::truth(true)},{},limits);
    }};
    const auto wrong_proof=synthesize_general_with_strategy(plan,problem,strategy);
    require(wrong_proof.diagnostic.status==Status::Unknown&&!wrong_proof.artifact&&!wrong_proof.bounded_exhaustion,
            "a verifier's valid but unrelated proof authorized synthesis");
    strategy=SynthesisStrategy{};
    strategy.counterexample=[](const p::Judgment&,const Limits&) {return std::optional<p::Values>{p::Values{}};};
    const auto rejected_model=synthesize_general_with_strategy(plan,problem,strategy);
    require(rejected_model.artifact&&replay_general(plan,problem,*rejected_model.artifact),
            "an unvalidated counterexample suppressed an exact proof");
    // The target proposes a constant; its verification condition needs a
    // quantified equality instantiated modulo a ground equality.
    const auto integer=p::Type::integer();
    const auto f=p::Term::constant("opaque",p::Type::arrow(integer,integer));
    const auto x=p::Term::free("x",integer), y=p::Term::free("y",integer), r=p::Term::free("r",integer);
    const auto bound=p::Term::bound(0,integer);
    auto plus=[](p::Term lhs,p::Term rhs) {return p::binary(p::Op::Add,lhs,rhs);};
    auto forall=p::Term::bind(p::Op::Forall,integer,p::equal(p::apply(f,plus(bound,bound)),bound));
    auto theory=p::Theory{}.with_constant(f.symbol(),f.type());
    g::Plan equational(theory,{{{"value","I",{x},{{"I",integer,{{x,{}}}}}}}},1);
    g::Problem equations{{x,y},{{0,r,{x}}},{{forall,p::equal(x,y)},p::equal(p::apply(f,plus(r,y)),x)}};
    strategy.verifiers={henpeck::algorithms::egraph::tactic()};
    const auto from_graph=synthesize_general_with_strategy(equational,equations,strategy);
    require(from_graph.artifact&&replay_general(equational,equations,*from_graph.artifact),
            "e-graph FSP1 proof did not authorize the exact candidate");
    equations.specification.assumptions.erase(p::equal(x,y));
    require(!replay_general(equational,equations,*from_graph.artifact),"source assumptions were not pinned");
    auto unsupported=synthesize_joint(R"(
(set-logic BV)
(synth-fun f () (_ BitVec 8) ((B (_ BitVec 8) (#x00))))
(constraint (= (f) #x00))
(check-synth)
)",1);
    require(!unsupported.artifact&&unsupported.diagnostic.status==Status::Unknown,
            "unsupported 8-bit execution representation accepted or misclassified");
    Limits tiny;tiny.bytes=3;
    bool limited=false;
    try{(void)serialize_synthesis(a,tiny);}catch(const Error& e){limited=e.status()==Status::ResourceLimit;}
    require(limited,"tiny serialization limit ignored");
    std::cout<<"checked joint SyGuS synthesis and adversarial replay passed\n";
}
