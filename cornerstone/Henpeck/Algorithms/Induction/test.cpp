#include "Induction.hpp"
#include "../../Solvers/Focused.hpp"
#include <iostream>

namespace a=henpeck::algorithms::induction;
namespace p=Firestone::proof;
namespace dt=p::dtt;
namespace ind=Henpeck::inductive;
static int checks=0;
static void check(bool b,const char* why){++checks;if(!b)throw std::runtime_error(why);}
template<class F>static void reject(F f,const char* why){
    bool bad=false;try{f();}catch(const p::Error&){bad=true;}check(bad,why);
}
static void natural(){
    p::Theory t;
    auto n=p::Term::free("n",p::Type::natural());
    auto q=p::Term::free("$e0",p::Type::natural());
    auto r=p::Term::free("r",p::Type::boolean());
    p::Budget b;
    auto goal=p::Judgment{{p::equal(q,q)},p::abstract(p::Op::Forall,n,p::equal(n,n),b)};
    auto plan=a::natural_plan(t,goal);
    check(plan.variable!=q,"fresh variable");
    auto cert=p::run_tactic(a::natural(),t,goal);
    check(bool(cert)&&cert->claim==goal&&bool(p::Kernel().check(t,*cert)),"natural proof");
    check(std::any_of(cert->nodes.begin(),cert->nodes.end(),[](const auto& x){return x.rule==p::Rule::NatInduction;}),"missing inductive inference");
    auto base=p::run_tactic(p::auto_tactic(),t,plan.base);
    auto step=p::run_tactic(p::auto_tactic(),t,plan.step);
    check(base.has_value()&&step.has_value(),"plan proofs");
    reject([&]{(void)a::assemble_natural(t,goal,*step,*base);},"reversed branches");
    auto bad=p::Judgment{{},r};
    check(!p::run_tactic(a::natural(),t,bad),"unsupported goal accepted");
    auto impossible=p::Judgment{{},p::Term::bind(p::Op::Forall,p::Type::natural(),p::Term::truth(false))};
    check(!a::natural()(t,impossible,{},{}),"false induction admitted");
}
static void structural(){
    auto s=ind::Signature::admit({{"Even",1},{"Odd",1}},{
        {"Even0",0,{}, {dt::zero()}},
        {"EvenS",0,{ind::Field::data(dt::nat()),ind::Field::recursive(1,{dt::var(0)})},{dt::succ(dt::var(1))}},
        {"OddS",1,{ind::Field::data(dt::nat()),ind::Field::recursive(0,{dt::var(0)})},{dt::succ(dt::var(1))}}
    });
    auto z=dt::zero(),one=dt::succ(z),two=dt::succ(one);
    auto e0=ind::construct(0),o1=ind::construct(2,{z,e0}),e2=ind::construct(1,{one,o1});
    auto pe=dt::lam(dt::nat(),dt::lam(ind::family(0,{dt::var(0)}),dt::nat()));
    auto po=dt::lam(dt::nat(),dt::lam(ind::family(1,{dt::var(0)}),dt::nat()));
    auto es=dt::lam(dt::nat(),dt::lam(ind::family(1,{dt::var(0)}),dt::lam(dt::nat(),dt::succ(dt::var(0)))));
    auto os=dt::lam(dt::nat(),dt::lam(ind::family(0,{dt::var(0)}),dt::lam(dt::nat(),dt::succ(dt::var(0)))));
    auto plan=a::structural_plan(s,{pe,po});
    check(plan.motive_types.size()==2&&plan.method_types.size()==3,"mutual method plan");
    for(std::size_t i=0;i<plan.method_types.size();++i)
        check(bool(ind::Checker(s).check(std::vector<dt::Expr>{z,es,os}[i],plan.method_types[i])),"method obligation");
    auto wf=a::structural(s,0,{pe,po},{z,es,os});
    if(!wf)throw p::Error(wf.diagnostic.message);
    check(bool(ind::check_serialized_for(s,ind::serialize(*wf.checked))),"FHI1 replay");
    auto application=dt::app(dt::app(wf.checked->term(),two),e2);
    p::Budget b;
    check(ind::normalize(s,application,b)==two,"computed mutual induction result");
    check(bool(ind::Checker(s).check(application,dt::nat())),"computed application checked");
    check(!a::structural(s,0,{pe,po},{z,z,os}),"ill-typed method");
    check(!a::structural(s,1,{pe},{z,es,os}),"motive count mismatch");
    check(!a::structural(s,0,{po,pe},{z,es,os}),"family mismatch");
    p::Limits tiny;tiny.steps=1;
    check(!a::structural(s,0,{pe,po},{z,es,os},tiny),"resource cap");
    // Dependent motive rather than a constant computational motive.
    auto motive=dt::lam(dt::nat(),dt::lam(ind::family(0,{dt::var(0)}),dt::id(dt::nat(),dt::var(1),dt::var(1))));
    auto odd_motive=dt::lam(dt::nat(),dt::lam(ind::family(1,{dt::var(0)}),dt::id(dt::nat(),dt::var(1),dt::var(1))));
    auto even_step=dt::lam(dt::nat(),dt::lam(ind::family(1,{dt::var(0)}),
        dt::lam(dt::id(dt::nat(),dt::var(1),dt::var(1)),dt::refl(dt::nat(),dt::succ(dt::var(2))))));
    auto odd_step=dt::lam(dt::nat(),dt::lam(ind::family(0,{dt::var(0)}),
        dt::lam(dt::id(dt::nat(),dt::var(1),dt::var(1)),dt::refl(dt::nat(),dt::succ(dt::var(2))))));
    auto proof=a::structural(s,0,{motive,odd_motive},{dt::refl(dt::nat(),z),even_step,odd_step});
    if(!proof)throw p::Error(proof.diagnostic.message);
    check(bool(ind::Checker(s).check(dt::app(dt::app(proof.checked->term(),two),e2),dt::id(dt::nat(),two,two))),"dependent property replay");
}
static void ranked(){
    p::Theory t;
    p::Budget b;
    auto v=p::Term::free("v",p::Type::natural());
    auto motive=p::abstract(p::Op::Lambda,v,p::equal(v,v),b);
    auto g=p::Term::free("g",p::Type::boolean());
    a::RankedRelation graph{{5,{2,1}},{1,{}},{3,{1}},{5,{2}}};
    auto plan=a::well_founded_plan(t,graph,motive,{g});
    check(plan.order==std::vector<std::size_t>({1,2,0,3}),"rank order");
    std::vector<p::Certificate> branches;
    for(const auto& j:plan.obligations){
        auto c=p::run_tactic(p::auto_tactic(),t,j);
        check(bool(c),"local branch solve");branches.push_back(*c);
    }
    auto cert=a::well_founded(t,graph,motive,{g},branches);
    check(bool(p::Kernel().check(t,cert))&&cert.claim.assumptions==p::Context{g},"well-founded proof replay");
    check(std::any_of(cert.nodes.begin(),cert.nodes.end(),[](const auto& n){return n.rule==p::Rule::ImpElim;}),"predecessor proof not discharged");
    auto wrong=graph;wrong[2].predecessors={0};
    reject([&]{(void)a::well_founded(t,wrong,motive,{g},branches);},"cyclic graph");
    wrong=graph;wrong[0].predecessors={9};
    reject([&]{(void)a::well_founded(t,wrong,motive,{g},branches);},"unknown predecessor");
    wrong=graph;wrong[0].predecessors={1,1};
    reject([&]{(void)a::well_founded(t,wrong,motive,{g},branches);},"duplicate predecessor");
    auto shuffled=branches;std::swap(shuffled[0],shuffled[1]);
    reject([&]{(void)a::well_founded(t,graph,motive,{g},shuffled);},"branch context not exact");
    auto values=a::ranked_fold<int>(graph,[](auto,const auto& preds){int n=1;for(auto i:preds)n+=i;return n;});
    check(values==std::vector<int>({4,1,2,3}),"ranked recursion");
    auto e=a::well_founded(t,{},motive,{g},{});
    check(e.claim.conclusion==p::Term::truth(true)&&bool(p::Kernel().check(t,e)),"empty relation");
    // Duplicate predecessor properties and overlapping common context.
    auto constant_motive=p::abstract(p::Op::Lambda,v,g,b);
    auto same=a::well_founded_plan(t,graph,constant_motive,{g});
    branches.clear();
    for(const auto& j:same.obligations)branches.push_back(*p::run_tactic(p::auto_tactic(),t,j));
    check(bool(p::Kernel().check(t,a::well_founded(t,graph,constant_motive,{g},branches))),"overlap context");
    auto n=p::Term::free("n",p::Type::integer());
    auto x=p::binary(p::Op::Sub,n,p::integer(1));
    a::MeasureTransition edge{{p::binary(p::Op::Le,p::integer(1),n)},{n},{x}};
    auto ranking=a::certify_measure(t,edge,henpeck::solvers::focused());
    check(bool(ranking)&&a::verify_measure(t,edge,*ranking),"symbolic rank certificate");
    auto increasing=edge;increasing.after={p::binary(p::Op::Add,n,p::integer(1))};
    check(!a::verify_measure(t,increasing,*ranking),"forged ranking");
    auto nonnegative=edge;nonnegative.guard.clear();
    check(!a::verify_measure(t,nonnegative,*ranking),"omitted guard");
}

static void ranked_wide_replay(){
    p::Theory t(p::Logic::IntuitionisticHOL);
    p::Policy policy;
    policy.allow_classical=false;
    p::Budget b;
    auto v=p::Term::free("v",p::Type::natural());
    auto motive=p::abstract(p::Op::Lambda,v,p::equal(v,v),b);
    a::RankedRelation graph(49,{0,{}});
    graph[0].rank=1;
    for(std::size_t i=1;i<graph.size();++i)graph[0].predecessors.push_back(i);

    p::Limits limits;
    limits.depth=12;
    limits.steps=40000;
    const auto plan=a::well_founded_plan(t,graph,motive,{},limits);
    std::vector<p::Certificate> branches;
    for(const auto& obligation:plan.obligations){
        const auto lhs=obligation.conclusion.args()[0];
        std::vector<p::ProofNode> nodes{{p::Rule::Refl,{},{lhs}}};
        if(!obligation.assumptions.empty()){
            // Give the wide branch most of the input proof steps.
            for(std::size_t i=0;i<200;++i)nodes.emplace_back(p::Rule::Weaken,
                                                           std::vector<p::ProofId>{i});
            nodes.emplace_back(p::Rule::Weaken,std::vector<p::ProofId>{nodes.size()-1},
                std::vector<p::Term>(obligation.assumptions.begin(),obligation.assumptions.end()));
        }
        const auto root=nodes.size()-1;
        branches.push_back(p::certificate(t,std::move(nodes),root,obligation));
    }
    const auto wide_branch=p::Kernel().check(t,branches[0],policy,limits);
    check(bool(wide_branch)&&wide_branch.steps>limits.steps/(graph.size()+1),
          "wide branch must exceed an equal slice of the replay budget");
    const auto cert=a::well_founded(t,graph,motive,{},branches,policy,limits);
    const auto artifact=p::serialize(cert);
    const auto replay=p::check_serialized(t,artifact,policy,limits);
    check(bool(replay)&&cert.claim.assumptions.empty(),"wide HOL certificate replay");
    check(artifact==p::serialize(a::well_founded(t,graph,motive,{},branches,policy,limits)),
          "deterministic ranked artifact");
    check(!p::check_serialized(p::Theory(),artifact,policy,limits),"wrong HOL foundation");

    auto tight=limits;
    tight.steps=p::Kernel().check(t,cert,policy,limits).steps;
    bool limit=false;
    try{(void)a::well_founded(t,graph,motive,{},branches,policy,tight);}
    catch(const p::Error& e){
        limit=e.status()==p::Status::ResourceLimit&&
              std::string(e.what()).find("ranked induction final replay:")==0;
    }
    check(limit,"planning, branch checking, and final replay share one step cap");

    branches[0].nodes.back().premises={branches[0].root};
    reject([&]{(void)a::well_founded(t,graph,motive,{},branches,policy,limits);},
           "cyclic branch proof rejected before import");
}

static void ranked_discharge(){
    p::Theory t(p::Logic::IntuitionisticHOL);
    p::Policy policy;
    policy.allow_classical=false;
    p::Budget b;
    auto v=p::Term::free("v",p::Type::natural());
    auto fn=p::Term::free("P",p::Type::arrow(p::Type::natural(),p::Type::boolean()));
    auto at=[&](const p::Term& n){return p::binary(p::Op::Apply,fn,n);};
    auto motive=p::abstract(p::Op::Lambda,v,at(v),b);
    auto p0=at(p::natural(0)),p1=at(p::natural(1)),p2=at(p::natural(2)),p3=at(p::natural(3));
    auto to0=p::implies(p1,p::implies(p2,p0)),to1=p::implies(p3,p1),to2=p::implies(p3,p2);
    p::Context common{p3,to0,to1,to2};
    a::RankedRelation graph{{2,{1,2,3}},{1,{3}},{1,{3}},{0,{}}};
    auto plan=a::well_founded_plan(t,graph,motive,common);
    std::vector<p::Certificate> branches{
        p::certificate(t,{{p::Rule::Assume,{},{to0}},{p::Rule::Assume,{},{p1}},
                          {p::Rule::ImpElim,{0,1}},{p::Rule::Assume,{},{p2}},
                          {p::Rule::ImpElim,{2,3}},{p::Rule::Weaken,{4},{p3,to1,to2}}},
                       5,plan.obligations[0])
    };
    for(std::size_t i=1;i<graph.size();++i){
        auto proof=p::run_tactic(p::auto_tactic(),t,plan.obligations[i],policy);
        check(bool(proof),"prove predecessor from common assumptions");
        branches.push_back(*proof);
    }
    const auto cert=a::well_founded(t,graph,motive,common,branches,policy);
    check(cert.claim==p::Judgment{common,p::conjunction(p::conjunction(p0,p1),p::conjunction(p2,p3))},
          "cut two used predecessors while retaining the overlapping common hypothesis");
    check(bool(p::Kernel().check(t,cert,policy)),"intuitionistic cut replay");
}

static void ranked_policy(){
    auto truth=p::Term::truth(true);
    auto t=p::Theory().with_axiom("branch_fact",truth);
    auto motive=p::Term::bind(p::Op::Lambda,p::Type::natural(),truth);
    a::RankedRelation graph{{1,{1,2}},{0,{}},{0,{}}};
    const auto plan=a::well_founded_plan(t,graph,motive);
    std::vector<p::Certificate> branches{
        p::certificate(t,{{p::Rule::Assume,{},{truth}}},0,plan.obligations[0]),
        p::certificate(t,{{p::Rule::Axiom,{},{},"branch_fact"}},0,plan.obligations[1]),
        p::certificate(t,{{p::Rule::Truth}},0,plan.obligations[2])
    };
    reject([&]{(void)a::well_founded(t,graph,motive,{},branches);},"ranked branch axiom denied");
    p::Policy policy;
    policy.allowed_axioms.insert("branch_fact");
    const auto cert=a::well_founded(t,graph,motive,{},branches,policy);
    check(std::count_if(cert.nodes.begin(),cert.nodes.end(),[](const auto& n){return n.rule==p::Rule::ImpElim;})==1,
          "identical predecessor properties share one cut");
    const auto checked=p::check_serialized(t,p::serialize(cert),policy);
    check(bool(checked)&&checked.diagnostic.status==p::Status::AxiomDependent&&
          checked.theorem->dependencies()==std::set<std::string>{"branch_fact"},
          "ranked replay preserves named axiom dependencies");
}

int main(){
    try{
        natural();structural();ranked();ranked_discharge();ranked_policy();ranked_wide_replay();
        std::cout<<checks<<" induction checks passed\n";
    }
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
