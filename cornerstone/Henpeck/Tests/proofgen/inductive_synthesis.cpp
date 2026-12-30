#include "../../Extraction/ProofGen/InductiveSynthesis.hpp"
#include <iostream>
using namespace Henpeck::proofgen;
namespace s=henpeck::algorithms::synthesis::inductive;
namespace dt=Firestone::proof::dtt;
namespace i=Henpeck::inductive;
int main() {
    auto sig=i::Signature::admit({{"Unit",0}},{{"unit",0,{},{}}});
    const auto nat=dt::nat(),zero=dt::zero(),one=dt::succ(zero),two=dt::succ(one);
    const auto type=dt::pi(nat,nat);
    auto ident=dt::lam(nat,dt::var(0));
    auto inc=dt::lam(nat,dt::succ(dt::var(0)));
    const s::Grammar grammar{"F",{{"F",type,{{ident,{}},{inc,{}}}}}};
    s::Plan plan(sig,grammar,1);
    s::Problem problem{type,{{{zero},nat,one},{{one},nat,two}}};
    auto result=synthesize_inductive(plan,problem);
    require(result.artifact.has_value(),result.diagnostic.message.c_str());
    const auto& a=*result.artifact;
    require(replay_inductive_synthesis(plan,problem,a),"valid inductive synthesis rejected");
    auto wire=serialize_inductive_synthesis(a);
    require(load_inductive_synthesis(wire,plan,problem).extraction.program==a.extraction.program,"inductive wire replay mismatch");
    auto modified=problem;modified.examples[1].expected=one;
    require(!replay_inductive_synthesis(plan,modified,a),"tampered examples accepted");
    s::Plan deeper(sig,grammar,2);
    require(!replay_inductive_synthesis(deeper,problem,a),"different height accepted");
    auto bad=a;bad.evidence+="x";
    require(!replay_inductive_synthesis(plan,problem,bad),"tampered FHI1 accepted");
    bad=a;bad.extraction.program.functions.clear();
    require(!replay_inductive_synthesis(plan,problem,bad),"tampered executable accepted");
    bool rejected=false;
    try{(void)load_inductive_synthesis(wire+"x",plan,problem);}catch(const Error&){rejected=true;}
    require(rejected,"trailing bytes accepted");
    std::cout<<"checked inductive synthesis and adversarial replay passed\n";
}
