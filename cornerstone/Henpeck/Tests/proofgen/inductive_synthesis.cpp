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
    const auto impossible=synthesize_inductive(plan,modified);
    require(!impossible.artifact&&impossible.diagnostic.status==Status::Unknown,
            "well-typed examples without a witness did not stay inconclusive");
    modified=problem;modified.examples[0].arguments.push_back(zero);
    require(synthesize_inductive(plan,modified).diagnostic.status==Status::Error,
            "overapplied example misclassified as a search failure");
    modified=problem;modified.examples[0].result_type=type;modified.examples[0].expected=ident;
    require(synthesize_inductive(plan,modified).diagnostic.status==Status::Error,
            "example with wrong result type misclassified as a search failure");
    s::Plan empty(sig,{"F",{{"F",type,{}}}},1);
    require(synthesize_inductive(empty,modified).diagnostic.status==Status::Error,
            "malformed example was hidden by an empty frontier");
    s::Plan deeper(sig,grammar,2);
    require(!replay_inductive_synthesis(deeper,problem,a),"different height accepted");
    auto bad=a;bad.evidence+="x";
    require(!replay_inductive_synthesis(plan,problem,bad),"tampered FHI1 accepted");
    bad=a;bad.extraction.program.functions.clear();
    require(!replay_inductive_synthesis(plan,problem,bad),"tampered executable accepted");
    bad=a;bad.extraction.erasure.push_back({"forged erasure","Nat"});
    require(!replay_inductive_synthesis(plan,problem,bad),"tampered erasure trace accepted");
    bool rejected=false;
    try{(void)load_inductive_synthesis(wire+"x",plan,problem);}catch(const Error&){rejected=true;}
    require(rejected,"trailing bytes accepted");
    Limits tiny;tiny.bytes=wire.size()-1;
    rejected=false;
    try{(void)load_inductive_synthesis(wire,plan,problem,tiny);}catch(const Error& e){rejected=e.status()==Status::ResourceLimit;}
    require(rejected,"bundle framing fell outside the byte budget");
    // The result type of this application contains the argument. Its equality
    // proof erases, but the selected Nat witness remains in the executable.
    const auto dependent=dt::sigma(nat,dt::id(nat,dt::var(0),dt::var(1)));
    const auto specialized=dt::sigma(nat,dt::id(nat,dt::var(0),one));
    const auto witness=dt::lam(nat,dt::Expr::make(dt::Kind::Pair,{dependent,dt::var(0),dt::refl(nat,dt::var(0))}));
    const auto dependent_type=dt::pi(nat,dependent);
    s::Plan constructive(sig,{"W",{{"W",dependent_type,{{witness,{}}}}}},1);
    const auto expected=dt::Expr::make(dt::Kind::Pair,{specialized,one,dt::refl(nat,one)});
    s::Problem dependent_problem{dependent_type,{{{one},specialized,expected}}};
    const auto checked=synthesize_inductive(constructive,dependent_problem);
    require(checked.artifact&&replay_inductive_synthesis(constructive,dependent_problem,*checked.artifact),
            "dependent example failed application-type replay");
    require(evaluate(checked.artifact->extraction.program,{numeric_value(Integer(7))}).number==Integer(7),
            "extracted dependent witness changed its computational component");

    // Enumerate methods for the kernel's structural list eliminator. Testing
    // on a longer list also exercises the extracted fold beyond the examples.
    const auto lists=i::Signature::admit({{"List",0}},{{"nil",0,{},{}},
        {"cons",0,{i::Field::data(nat),i::Field::recursive(0)}, {}}});
    const auto list=i::family(0), length_type=dt::pi(list,nat);
    auto step=[&](dt::Expr body) {return dt::lam(nat,dt::lam(list,dt::lam(nat,std::move(body))));};
    const auto fold=s::fold_rule(lists,0,list,{dt::lam(list,nat)},std::vector<std::string>{"Base","Step"});
    s::Plan recursive(lists,{"Length",{
        {"Length",length_type,{fold}},
        {"Base",nat,{{zero,{}},{one,{}}}},
        {"Step",dt::pi(nat,dt::pi(list,type)),{{step(dt::var(0)),{}},{step(dt::succ(dt::var(0))),{}}}}
    }},2);
    const auto nil=i::construct(0), singleton=i::construct(1,{zero,nil});
    const s::Problem length{length_type,{{{nil},nat,zero},{{singleton},nat,one}}};
    const auto folded=synthesize_inductive(recursive,length);
    require(folded.artifact&&replay_inductive_synthesis(recursive,length,*folded.artifact),
            "structurally recursive synthesized candidate did not replay");
    const auto list_type=data_type("List");
    auto argument=data_value(list_type,"nil");
    for (int j=0;j<3;++j) argument=data_value(list_type,"cons",{numeric_value(Integer(j)),argument});
    require(evaluate(folded.artifact->extraction.program,{argument}).number==Integer(3),
            "extracted structural recursion changed its result");
    std::cout<<"checked inductive synthesis and adversarial replay passed\n";
}
