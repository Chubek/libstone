#include "GrammarText.hpp"
#include "DSLGen.hpp"
#include <iostream>

namespace s=henpeck::algorithms::synthesis;
namespace p=Firestone::proof;
namespace hp=henpeck::plugins;
static int checks=0;
static void check(bool b,const char* why){++checks;if(!b)throw std::runtime_error(why);}
template<class F>static void reject(F f,const char* why){
    bool bad=false;try{f();}catch(const p::Error&){bad=true;}check(bad,why);
}
static p::Term num(std::int64_t n){return p::Term::number(p::Integer(n));}
static void int_synth(){
    p::Theory theory;
    auto x=p::Term::free("x",p::Type::integer());
    auto y=p::Term::free("y",p::Type::integer());
    auto r=p::Term::free("result",p::Type::integer());
    auto desired=p::binary(p::Op::Add,x,y);
    s::Query q{s::parse_grammar("((I Int (0 x y (+ I I))))",{x,y}),{x,y},r,{{},p::equal(r,desired)}};
    auto result=s::cegis(theory,q);
    if(!result.proof)throw std::runtime_error(result.diagnostic);
    check(result.status==p::Status::Checked&&result.candidate.has_value(),"integer synthesis");
    check(s::verify(theory,q,*result.candidate,*result.proof),"integer proof replay");
    check(result.pruned>=3&&!result.counterexamples.empty()&&result.verified>=1,"CEGIS pruning");
    check(!s::verify(theory,q,p::binary(p::Op::Sub,x,y),*result.proof),"out-of-grammar substitution");
    check(!s::verify(theory,q,x,*result.proof),"wrong candidate certificate");
    check(!s::verify(theory,q,*result.candidate,p::certificate(theory,{{p::Rule::Truth}},0,{{},p::Term::truth(true)})),"wrong judgment rejected");
    bool refutable=false;
    for(const auto& sample:result.counterexamples)if(s::verify_counterexample(theory,q,num(0),sample))refutable=true;
    check(refutable,"stored counterexample accepted");
    p::Values invalid{{x,p::Integer(99)}};
    check(!s::verify_counterexample(theory,q,num(0),invalid),"incomplete valuation");
    p::Values satisfying{{x,p::Integer(-1)},{y,p::Integer(1)}};
    check(!s::verify_counterexample(theory,q,num(0),satisfying),"non-counterexample");
    hp::Language language{"Calc","expr",{{"expr",p::Type::integer()}},{}};
    hp::Constructor signature{"Plus","expr",{{"x","Int"},{"y","Int"}},x};
    auto material=s::materialize(theory,q,result,language,signature);
    check(hp::DSLGen(material.model).evaluate("Plus(40,2)").value==p::Integer(42),"DSLGen actual generated interpreter");
    check(material.model.check(material.law).status()==p::Status::Checked,"generated constructor proof replay");
    auto bad=signature;bad.fields[0].name="other";
    reject([&]{(void)s::materialize(theory,q,result,language,bad);},"wrong DSL signature");
    auto impossible=q;impossible.grammar=s::parse_grammar("((I Int (0 x y)))",{x,y});
    auto fail=s::cegis(theory,impossible);
    check(!fail.proof&&fail.status==p::Status::Unknown,"finite grammar exhaustion not theorem");
    auto no_proof=s::cegis(theory,q,{},[](const auto& t,const auto&,const auto&,auto l){
        return std::optional<p::Certificate>(p::certificate(t,{{p::Rule::Truth}},0,{{},p::Term::truth(true)},l));
    });
    check(!no_proof.candidate&&!no_proof.proof&&no_proof.status!=p::Status::Checked,"forged verifier");
    // A genuine external model outside the deterministic sample domain
    // must pass independent reconstruction; a forged one must be ignored.
    s::Query guarded{s::parse_grammar("((I Int (0 x)))",{x}),{x},r,
        {{p::equal(x,num(42))},p::equal(r,x)}};
    auto oracle=[&](const auto&,const auto&,const auto&,auto){
        return std::optional<p::Values>({{x,p::Integer(42)}});
    };
    auto guided=s::cegis(theory,guarded,{},s::default_verifier(),{},{},oracle);
    check(guided.proof.has_value()&&guided.counterexamples.size()==1&&guided.rejected_models==1,
          "oracle replay or invalid-model rejection");
    auto forged=[&](const auto&,const auto&,const auto&,auto){
        return std::optional<p::Values>({{x,p::Integer(0)}});
    };
    auto not_pruned=s::cegis(theory,guarded,{},s::default_verifier(),{},{},forged);
    check(not_pruned.proof.has_value()&&not_pruned.rejected_models>=1&&not_pruned.counterexamples.empty(),
          "forged oracle model altered result");
    auto wrongly_scoped=q;wrongly_scoped.specification.assumptions.insert(p::equal(r,num(0)));
    check(s::cegis(theory,wrongly_scoped).status==p::Status::Error,"guard references result");
    auto invalid_start=q;invalid_start.grammar.start="Other";
    check(s::cegis(theory,invalid_start).status==p::Status::Error,"unknown grammar start");
    auto unproductive=q;unproductive.grammar=s::parse_grammar("((I Int ((+ I I))))",q.inputs);
    check(s::cegis(theory,unproductive).status==p::Status::Error,"unproductive grammar");
    auto bad_sort=q;bad_sort.grammar=s::parse_grammar("((I Int ((= I I) x)))",q.inputs);
    check(s::cegis(theory,bad_sort).status==p::Status::Error,"production sort mismatch");
    auto limited=s::SearchLimits{};limited.terms=1;
    check(s::cegis(theory,q,limited).status==p::Status::ResourceLimit,"term budget");
}
static void finite_synth(){
    p::Theory t;
    auto ty=p::Type::bits(3);
    auto x=p::Term::free("x",ty),y=p::Term::free("y",ty),r=p::Term::free("r",ty);
    auto want=p::binary(p::Op::BvXor,x,y);
    auto grammar=s::parse_grammar("((E (_ BitVec 3) (x y (_ bv0 3) (bvxor E E) (bvand E E))))",{x,y});
    s::Query q{grammar,{x,y},r,{{},p::equal(r,want)}};
    auto result=s::cegis(t,q);
    if(!result.proof)throw p::Error(result.diagnostic);
    check(s::verify(t,q,*result.candidate,*result.proof),"BV grammar proof");
    for(std::int64_t a=0;a<8;++a)for(std::int64_t b=0;b<8;++b){
        p::Budget budget;
        auto got=p::evaluate(*result.candidate,{{x,p::Integer(a)},{y,p::Integer(b)}},budget);
        check(got.to_int64()==(a^b),"independent BV witness computation");
    }
    check(!s::verify_counterexample(t,q,y,{{x,p::Integer(8)},{y,p::Integer(1)}}),"BV overflow rejected");
    reject([&]{(void)s::parse_grammar("((E (_ BitVec 3) ((_ bv8 3))))",{x,y});},"invalid literal");
    // Restricted multi-sort productions: root Bool compares Int terms.
    auto a=p::Term::free("a",p::Type::integer()),b=p::Term::free("b",p::Type::integer());
    auto c=p::Term::free("c",p::Type::boolean());
    auto gr=s::parse_grammar("((P Bool (true false (<= I I))) (I Int (a b)))",{a,b});
    s::Query compare{gr,{a,b},c,{{},p::equal(c,p::binary(p::Op::Le,a,b))}};
    auto found=s::cegis(t,compare);
    check(found.proof.has_value()&&s::verify(t,compare,*found.candidate,*found.proof),"multi-sort grammar synthesis");
    reject([&]{(void)s::parse_grammar("((E Int (a))) garbage",{a});},"trailing source rejected");
    reject([&]{(void)s::parse_grammar("((E Int (a));unterminated",{a});},"truncated source rejected");
    // No false counterexample from an axiomatic theory: even if reflected
    // values falsify a candidate, the axiom context could exclude them.
    auto ax=t.with_axiom("A",p::Term::truth(false));
    check(!s::verify_counterexample(ax,q,x,{{x,p::Integer(0)},{y,p::Integer(1)}}),"axiomatic model not authoritative");
}
int main(){
    try{int_synth();finite_synth();std::cout<<checks<<" synthesis checks passed\n";}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
