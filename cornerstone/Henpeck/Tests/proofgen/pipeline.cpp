#include "../../Extraction/ProofGen/Pipeline.hpp"
#include "../../Extraction/ProofGen/Arguments.hpp"
#include <fstream>
#include <filesystem>
#include <iostream>
namespace pg=Henpeck::proofgen;
namespace fp=Firestone::proof;
namespace dt=fp::dtt;
namespace fs=std::filesystem;
static void check(bool b,const char* message){if(!b)throw pg::Error(message);}
int main(int argc,char** argv){
    auto f=dt::lam(dt::nat(),dt::succ(dt::var(0)));
    auto typed=dt::Checker().check(f,dt::pi(dt::nat(),dt::nat()));check(bool(typed),"constructive source invalid");
    auto proof=dt::serialize(typed.checked->term(),typed.checked->type());
    auto custom=pg::describe_profile(pg::parse_profile("name mylang\ndelimiters []\nkeyword E-Prim primitive\n"));
    auto extraction=pg::extract_pipeline(proof,"mylang",custom);check(pg::replay_pipeline(extraction),"constructive target replay");
    check(pg::replay_pipeline(pg::deserialize_pipeline(pg::serialize_pipeline(extraction))),"constructive pipeline wire");
    check(pg::evaluate(extraction.compilation.verified.output,{pg::numeric_value(pg::Integer(41))}).number==pg::Integer(42),"extracted function result");
    auto changed=extraction;changed.source+=" ";check(!pg::replay_pipeline(changed),"source tamper accepted");
    changed=extraction;changed.compilation.target.files["program.hp"]+=" ";check(!pg::replay_pipeline(changed),"target source tamper accepted");
    check(!pg::replay_pipeline(extraction,pg::Origin::Constructive,proof,"python",custom),"target pin mismatch");
    std::string source="(set-logic ALL)\n(synth-fun f ((a Bool)) Bool ((B Bool (a false (not B)))))\n(declare-var x Bool)\n(constraint (= (f x) (not x)))\n(check-synth)\n";
    auto synth=pg::synthesize_pipeline(source,2,"python");check(pg::replay_pipeline(synth),"joint synthesis replay");
    check(!pg::evaluate(synth.compilation.verified.output,{pg::boolean_value(true)}).boolean,"synthesized result");
    changed=synth;changed.height=1;check(!pg::replay_pipeline(changed),"synthesis height tamper accepted");
    changed=synth;changed.origin=pg::Origin::CheckedIR;check(!pg::replay_pipeline(changed),"origin substitution accepted");
    auto demo=pg::verified_compiler_pipeline("python");check(pg::replay_pipeline(demo),"verified compiler theorem replay");
    const auto& p=demo.compilation.verified.output;
    check(pg::show(pg::evaluate(p,pg::parse_arguments(p,{"PGSucc(PGSucc(PGZero()))"})))=="PGAddOne(PGAddOne(PGHalt()))","extracted compiler execution");
    changed=demo;changed.source_evidence+="x";check(!pg::replay_pipeline(changed),"compiler proof tamper accepted");
    auto dag=pg::parse_pass_plan("scalars 0\nproducts 1\ncontrol 1\n");
    auto d=pg::extract_pipeline(proof,"python",{}, {},&dag);check(pg::replay_pipeline(d),"DAG pipeline replay");
    check(d.compilation.verified.passes.size()==3,"DAG pipeline count");
    // Actual axiom-free HOL definition theorem accepted; arbitrary existence is not.
    fp::Budget b;auto I=fp::Type::integer();auto x=fp::Term::free("x",I),body=fp::binary(fp::Op::Add,x,fp::integer(1));
    auto theory=fp::Theory{}.with_definition("increment",fp::lambda(x,body,b));
    pg::HOLEquation eq{"increment",{x},body};auto goal=pg::hol_equation_detail::goal(theory,eq,b);
    auto cert=henpeck::algorithms::synthesis::default_verifier()(theory,goal,{},{});
    check(cert.has_value(),"HOL proof generation");auto fst=fp::serialize_theory(theory),fsp=fp::serialize(*cert);
    auto hol=pg::hol_pipeline(fst,fsp,"increment","python");
    check(pg::replay_pipeline(hol)&&pg::evaluate(hol.compilation.verified.output,{pg::numeric_value(pg::Integer(41),pg::int_type())}).number==pg::Integer(42),"HOL extraction pipeline");
    // Existing machine-code decoder provides independent proof on the bytes.
    auto W=pg::bv64_type();pg::Program word{{},{{"twice",{{"x",W}},W,pg::primitive("add",W,{pg::variable("x",W),pg::variable("x",W)})}},"twice"};
    auto machine=pg::compile_ir_pipeline(word,"x86-64");
    check(pg::replay_pipeline(machine)&&machine.compilation.target.assurance==pg::Assurance::CheckedMachine,"checked machine artifact");
    changed=machine;changed.compilation.target.files["machine.bin"][0]^=1;check(!pg::replay_pipeline(changed),"modified machine bytes accepted");
    const std::string language=R"HEN(language Calculator {
      root Expression;
      sort Expression: Int;
      constructor Literal(x:Int): Expression = x;
      constructor Combine(left:Expression, weight:Int, right:Expression): Expression = left * weight + right;
    })HEN";
    const auto calculator=pg::language_pipeline(language,"python");
    const auto language_wire=pg::serialize_pipeline(calculator);
    check(pg::serialize_pipeline(pg::deserialize_pipeline(language_wire))==language_wire,"language pipeline wire");
    const auto& eval=calculator.compilation.verified.output;
    check(pg::evaluate(eval,pg::parse_arguments(eval,{"Combine(Literal(-3),-10,Literal(12))"})).number==pg::Integer(42),
          "recursive language field denotations in source order");
    auto frontend=pg::deserialize_language_frontend(calculator.source_evidence);
    check(frontend.files.count("grammar.tria")&&frontend.files.count("grammar.nt")&&frontend.files.count("Calculator.asdl")&&
          frontend.files.count("run.py")&&frontend.files.count("Combine_definition.fsp"),"missing generator products");
    changed=calculator;
    frontend.files.at("grammar.nt")+='\n';
    changed.source_evidence=pg::serialize_language_frontend(frontend.files,frontend.producer);
    check(!pg::replay_pipeline(changed),"foreign frontend artifact accepted");
    pg::Limits stricter;
    --stricter.steps;
    bool limited=false;
    try{(void)pg::deserialize_pipeline(language_wire,stricter);}
    catch(const pg::Error& e){limited=e.status()==pg::Status::ResourceLimit;}
    check(limited,"embedded language limits exceeded replay policy");
    const std::string cross_family=R"HEN(language Cross {
      root Expr;
      sort Expr: Int;
      sort Atom: Int;
      constructor Literal(x:Int): Atom = x;
      constructor Use(x:Atom): Expr = x;
    })HEN";
    bool unsupported=false;
    try{(void)pg::language_pipeline(cross_family,"python");}
    catch(const pg::Error& e){unsupported=e.status()==pg::Status::Unknown;}
    check(unsupported,"unsupported cross-family language lowered");
    // This fixture drives actual CLI regression tests.
    if(argc==2){auto out=fs::path(argv[1]);fs::create_directories(out);
        auto write=[&](auto n,const std::string& data){std::ofstream f(out/n,std::ios::binary);f.write(data.data(),static_cast<std::streamsize>(data.size()));check(bool(f),"fixture output");};
        write("successor.fsd",proof);write("increment.fst",fst);write("increment.fsp",fsp);write("twice.hpir",pg::serialize(word));write("custom.profile",custom);write("joint.sl",source);write("passes.txt","scalars 0\nproducts 1\ncontrol 1\n");
        write("calculator.hen",language);
    }
    std::cout<<"constructive, synthesis, HOL equation, checked compiler, DAG and actual machine pipelines passed\n";
}
