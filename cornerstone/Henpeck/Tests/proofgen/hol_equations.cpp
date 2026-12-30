#include "../../Extraction/ProofGen/HOLEquations.hpp"
#include <iostream>
using namespace Henpeck::proofgen;
namespace p=Firestone::proof;
namespace s=henpeck::algorithms::synthesis;
int main() {
    p::Budget budget;
    auto I=p::Type::integer();
    auto x=p::Term::free("x",I),body=p::binary(p::Op::Add,x,p::integer(1));
    auto theory=p::Theory{}.with_definition("increment",p::lambda(x,body,budget));
    HOLEquation eq{"increment",{x},body};
    auto goal=hol_equation_detail::goal(theory,eq,budget);
    auto proof=s::default_verifier()(theory,goal,{},{});
    require(proof.has_value(),"unable to prove definitional equation");
    auto cert=p::serialize(*proof);
    auto a=extract_hol_equation(theory,eq,cert);
    require(replay_hol_equation(theory,eq,a),"valid equation not replayed");
    require(a.program.functions.front().body==primitive("add",int_type(),{variable("p0",int_type()),number(Integer(1),int_type())}),"wrong equation body");
    auto wire=serialize_hol_equation(a);
    require(load_hol_equation(wire,theory,eq).program==a.program,"equation roundtrip mismatch");
    auto bad=a;bad.certificate+="x";
    require(!replay_hol_equation(theory,eq,bad),"forged certificate accepted");
    bad=a;bad.program.functions.front().body=number(Integer(9),int_type());
    require(!replay_hol_equation(theory,eq,bad),"tampered executable accepted");
    auto changed=eq;changed.rhs=x;
    require(!replay_hol_equation(theory,changed,a),"wrong equation accepted");
    auto existential=p::Judgment{{},p::Term::bind(p::Op::Exists,I,p::equal(p::Term::bound(0,I),p::integer(1)))};
    // A genuine existential introduction, not a purported executable definition.
    auto witness=p::certificate(theory,{{p::Rule::Refl,{}, {p::integer(1)}},
        {p::Rule::ExistsIntro,{0},{existential.conclusion,p::integer(1)}}},1,existential);
    require(bool(p::Kernel().check(theory,witness)),"test could not construct existential proof");
    bool rejected=false;
    try{(void)extract_hol_equation(theory,eq,p::serialize(witness));}catch(const Error&){rejected=true;}
    require(rejected,"existential proof incorrectly extracted");
    // Axiom-only claim, even with an exact function equation, cannot authorize extraction.
    auto assumed=p::Theory{}.with_constant("increment",p::Type::arrow(I,I));
    auto ax_goal=hol_equation_detail::goal(assumed,eq,budget);
    assumed=assumed.with_axiom("implementation",ax_goal.conclusion);
    auto ax_cert=p::certificate(assumed,{{p::Rule::Axiom,{},{},"implementation"}},0,ax_goal);
    rejected=false;
    try{(void)extract_hol_equation(assumed,eq,p::serialize(ax_cert));}catch(const Error&){rejected=true;}
    require(rejected,"axiom-based function equation accepted");
    std::cout<<"checked universal HOL equation extraction and adversarial replay passed\n";
}
