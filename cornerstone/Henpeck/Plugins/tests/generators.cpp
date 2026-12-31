#include "../Generators.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>

namespace hp=henpeck::plugins;
namespace p=Firestone::proof;
namespace fs=std::filesystem;
static void check(bool condition,const char* why){if(!condition)throw std::runtime_error(why);}
template<class F>static void rejects(F&& f){bool failed=false;try{f();}catch(const p::Error&){failed=true;}check(failed,"expected rejection");}
static void write(const fs::path& out,const hp::Files& files){
    fs::create_directories(out);
    for(const auto& [name,data]:files){
        std::ofstream file(out/name,std::ios::binary);
        file.write(data.data(),static_cast<std::streamsize>(data.size()));
        if(!file)throw std::runtime_error("cannot write fixture");
    }
}
static hp::Language language(){
    auto i=p::Type::integer(),n=p::Type::natural(),b=p::Type::boolean();
    auto x=p::Term::free("x",i),y=p::Term::free("y",i);
    auto a=p::Term::free("a",b),c=p::Term::free("c",b);
    auto u=p::Term::free("u",n),v=p::Term::free("v",n);
    return {"Arithmetic","formula",{{"formula",b},{"expr",i},{"natural",n}},{
        {"Eq","formula",{{"x","expr"},{"y","expr"}},p::equal(x,y)},
        {"True","formula",{},p::Term::truth(true)},
        {"LiteralEq","formula",{},p::equal(p::Term::number(p::Integer(3),n),p::Term::number(p::Integer(3),n))},
        {"False","formula",{},p::Term::truth(false)},
        {"And","formula",{{"a","formula"},{"c","formula"}},p::conjunction(a,c)},
        {"Not","formula",{{"a","formula"}},p::negate(a)},
        {"BoolValue","formula",{{"a","Bool"}},a},
        {"NaturalEq","formula",{{"u","natural"},{"v","natural"}},p::equal(u,v)},
        {"Lit","expr",{{"x","Int"}},x},
        {"Add","expr",{{"x","expr"},{"y","expr"}},p::binary(p::Op::Add,x,y)},
        {"Mul","expr",{{"x","expr"},{"y","expr"}},p::binary(p::Op::Mul,x,y)},
        {"Neg","expr",{{"x","expr"}},p::unary(p::Op::Neg,x)},
        {"N","natural",{{"u","Nat"}},u},
        {"S","natural",{{"u","natural"}},p::unary(p::Op::Succ,u)}
    }};
}
int main(int argc,char** argv){
    try{
        if(argc!=2)throw std::runtime_error("usage: generators OUTDIR");
        hp::CompiledLanguage m(language());
        hp::DSLGen dsl(m);hp::CCLog cc(m);hp::QuoinTeX tex(m.theory());
        auto x=p::Term::free("x",p::Type::integer());
        auto symbol=p::Term::constant("Arithmetic.eval.Lit",p::Type::arrow(x.type(),x.type()));
        auto applied=p::binary(p::Op::Apply,symbol,x);
        p::Judgment goal{{},p::equal(applied,x)};
        hp::Law law{"literal_exact",goal,p::certificate(m.theory(),{{p::Rule::Convert,{}, {applied,x}}},0,goal)};
        auto registry=hp::GeneratorRegistry::standard();
        check(registry.names().size()==3&&registry.generate("CCLog",m,{law}).count("profile.yaml"),"standard generator registry");
        registry.add("Custom",[](const hp::CompiledLanguage&,const std::vector<hp::Law>&,const p::Policy&){return hp::Files{{"notes.txt","custom"}};});
        check(registry.generate("Custom",m,{law}).count("literal_exact.fsp"),"automatic checked evidence package");
        registry.add("Forged",[](const hp::CompiledLanguage&,const std::vector<hp::Law>&,const p::Policy&){return hp::Files{{"fake.fsp","FORGED"}};});
        rejects([&]{(void)registry.generate("Forged",m,{law});});
        registry.add("Traversal",[](const hp::CompiledLanguage&,const std::vector<hp::Law>&,const p::Policy&){return hp::Files{{"../outside","bad"}};});
        rejects([&]{(void)registry.generate("Traversal",m,{law});});
        auto status=m.check(law);check(status.status()==p::Status::Checked,"law status");
        // A checked equation supplies the executable constructor denotation.
        auto rhs=m.theory().definitions().at("Arithmetic.eval.Lit");
        p::Judgment def_goal{{},p::equal(symbol,rhs)};
        hp::Law def_law{"literal_definition",def_goal,p::certificate(m.theory(),{{p::Rule::Definition,{},{},"Arithmetic.eval.Lit"}},0,def_goal)};
        auto signature=m.constructor("Lit");
        signature.semantics=p::Term::number(p::Integer(99));
        auto extracted=hp::from_definition(m.language(),signature,m.theory(),def_law);
        check(extracted.semantics==x,"proof-directed definition extraction");
        rejects([&]{(void)hp::from_definition(m.language(),signature,m.theory(),law);});
        // Search for a missing constructor's denotation from the postcondition.
        hp::Language open{"Synth","expr",{{"expr",p::Type::integer()}},{}};
        auto y=p::Term::free("y",x.type()),r=p::Term::free("result",x.type());
        hp::SynthesisRequest request{{"Plus","expr",{{"x","Int"},{"y","Int"}},x},r,
                                     p::equal(r,p::binary(p::Op::Add,x,y)),{}, {p::Op::Add}};
        auto solved=hp::synthesize(open,request);
        check(solved.model&&solved.law&&solved.status==p::Status::Checked&&solved.tried>1,"typed proof-directed synthesis");
        check(hp::DSLGen(*solved.model).evaluate("Plus(12,34)").value==p::Integer(46),"synthesized interpreter");
        write(fs::path(argv[1])/"synthesized",hp::DSLGen(*solved.model).generate({*solved.law}));
        auto denied=hp::synthesize(open,request,p::Theory{},[](const p::Theory& t,const p::Judgment& j,const p::Policy&,p::Limits lim){
            return std::optional<p::Certificate>(p::certificate(t,{{p::Rule::Truth}},0,j,lim));
        });
        check(!denied.model&&!denied.law&&denied.status==p::Status::Unknown,"forged synthesis certificate rejected");
        const auto result=dsl.evaluate(" Eq ( Add(Lit(-12),Mul(Lit(2),Lit(7))), Lit(2) )\n");
        check(result.canonical=="Eq(Add(Lit(-12),Mul(Lit(2),Lit(7))),Lit(2))"&&result.value==p::Integer(1),"canonical arithmetic");
        check(result.type==p::Type::boolean(),"result denotation");
        check(dsl.evaluate("Eq(Lit(123456789012345678901234567890),Lit(123456789012345678901234567890))").value==p::Integer(1),"bigints exact");
        check(dsl.evaluate("And(Not(False()),NaturalEq(S(N(12)),N(13)))").value==p::Integer(1),"mixed sorts");
        check(dsl.evaluate("BoolValue(false)").value==p::Integer(0),"bool literal");
        for(const auto* input:{"", "True", "True() trailing","Eq(True(),Lit(1))","Eq(Lit(-0),Lit(0))","Eq(Lit(01),Lit(1))","NaturalEq(N(-1),N(1))","BoolValue(1)","Not(True(),False())","Unknown()","Eq(Add(Lit(1)),Lit(1))"}){
            rejects([&]{(void)dsl.evaluate(input);});
            rejects([&]{(void)dsl.canonicalize(input);});
        }
        auto bad=law;bad.goal={{},p::Term::truth(false)};
        rejects([&]{(void)dsl.generate({bad});});
        bad=law;bad.proof.nodes[0].terms[1]=p::Term::number(p::Integer(5));
        rejects([&]{(void)cc.generate({bad});});
        rejects([&]{(void)tex.generate({bad});});
        rejects([&]{(void)dsl.generate({law,law});});
        auto wrong=language();wrong.constructors[0].fields[0].sort="formula";
        rejects([&]{hp::CompiledLanguage bad_model(wrong);});
        wrong=language();wrong.constructors[0].semantics=p::Term::free("absent",p::Type::boolean());
        rejects([&]{hp::CompiledLanguage bad_model(wrong);});
        wrong=language();wrong.constructors[0].name="bad'\n";
        rejects([&]{hp::CompiledLanguage bad_model(wrong);});
        wrong=language();wrong.sorts.push_back({"voidsort",p::Type::integer()});
        wrong.constructors.push_back({"Loop","voidsort",{{"x","voidsort"}},x});
        rejects([&]{hp::CompiledLanguage bad_model(wrong);});
        auto tiny=p::Limits{};tiny.depth=10;tiny.bits=8;
        hp::CompiledLanguage bounded(language(),p::Theory{},tiny);hp::DSLGen small(bounded);
        rejects([&]{(void)small.evaluate("Not(Not(Not(Not(Not(Not(Not(Not(Not(Not(True()))))))))))");});
        write(fs::path(argv[1])/"bounded",small.generate());
        // Exact theory mismatch, including unrelated changes, cannot be
        // papered over by a theorem name or certificate's claimed status.
        hp::CompiledLanguage changed(language(),p::Theory{}.with_sort("different"));
        rejects([&]{(void)changed.check(law);});
        auto axiom=p::Theory{}.with_axiom("A.x_$",p::Term::truth(true));
        hp::CompiledLanguage axiomatic(language(),axiom);
        p::Judgment ax_goal{{},p::Term::truth(true)};
        hp::Law ax{"axiom_law",ax_goal,p::certificate(axiomatic.theory(),{{p::Rule::Axiom,{},{},"A.x_$"}},0,ax_goal)};
        rejects([&]{(void)axiomatic.check(ax);});
        p::Policy policy;policy.allowed_axioms={"A.x_$","permitted_but_unused"};policy.allow_classical=false;
        check(axiomatic.check(ax,policy).status()==p::Status::AxiomDependent,"axiom provenance");
        auto ax_tex=hp::QuoinTeX(axiomatic.theory()).generate({ax},policy);
        check(ax_tex.at("proof.tex").find("AXIOM\\_DEPENDENT")!=std::string::npos,"axiom status exported");
        check(ax_tex.at("proof.tex").find("Axiom dependencies: A.x\\_\\$")!=std::string::npos,"escaped axiom dependency");
        write(fs::path(argv[1])/"dsl",dsl.generate({law}));
        write(fs::path(argv[1])/"cc",cc.generate({law}));
        write(fs::path(argv[1])/"tex",tex.generate({law}));
        write(fs::path(argv[1])/"axiom",registry.generate("QuoinTeX",axiomatic,{ax},policy));
        auto witness=p::dtt::Checker().check(p::dtt::zero(),p::dtt::nat());
        check(bool(witness),"DTT witness");
        write(fs::path(argv[1])/"constructive",hp::constructive_document("zero_witness",*witness.checked));
        std::cout<<"Henpeck generator checks passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
