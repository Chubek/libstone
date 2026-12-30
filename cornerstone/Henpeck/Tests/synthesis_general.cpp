#include "Algorithms/Synthesis/JointSygus.hpp"
#include "Algorithms/Synthesis/GeneralWire.hpp"
#include "Algorithms/Synthesis/SemanticModels.hpp"
#include "Algorithms/Synthesis/Witness.hpp"
#include "Algorithms/Synthesis/EvidenceWire.hpp"
#include "Algorithms/Synthesis/DSLGen.hpp"
#include <iostream>
#include <fstream>
namespace s=henpeck::algorithms::synthesis;
namespace g=s::general;
namespace p=Firestone::proof;
namespace hp=henpeck::plugins;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(int argc,char** argv){
    auto joint=g::parse_joint_sygus(R"(
      (set-logic ALL)
      (synth-fun f ((a Bool)) Bool ((B Bool (a false (not B)))))
      (synth-fun g ((b Bool)) Bool ((B Bool (b false (not B)))))
      (declare-var x Bool)
      (constraint (= (f x) (not x)))
      (constraint (= (g (f x)) x))
      (check-synth)
    )");
    g::Plan plan(p::Theory{},joint.domain,2);
    auto result=g::solve(plan,joint.problem);
    if(!result.evidence.candidate)std::cerr<<result.diagnostic.message<<"\n";
    CHECK(result.diagnostic.status==p::Status::Checked&&result.evidence.candidate&&result.evidence.optimal);
    CHECK(result.evidence.refutations.size()>0);
    CHECK(g::verify(plan,joint.problem,*result.evidence.candidate,*result.evidence.proof));
    auto wire=g::serialize_evidence(result.evidence);
    auto reloaded=g::deserialize_plan(g::serialize_plan(plan));
    CHECK(g::replay_serialized(reloaded,joint.problem,{},wire).status==p::Status::Checked);
    CHECK(g::replay_serialized(reloaded,joint.problem,{},wire+"!").status==p::Status::Error);
    auto broken=result.evidence;broken.refutations.erase(broken.refutations.begin());
    CHECK(g::replay(plan,joint.problem,{},broken).status==p::Status::Error);
    auto changed=joint.problem;changed.specification.conclusion=p::negate(changed.specification.conclusion);
    CHECK(g::replay_serialized(plan,changed,{},wire).status==p::Status::Error);
    g::Cost custom;custom.weights[p::Op::Not]=20;
    auto expensive=g::solve(plan,joint.problem,custom);
    CHECK(expensive.evidence.optimal&&g::replay(plan,joint.problem,custom,expensive.evidence).status==p::Status::Checked);
    g::Plan shallow(p::Theory{},joint.domain,1);
    auto no=g::solve(shallow,joint.problem);
    CHECK(no.evidence.infeasible);
    CHECK(g::replay_serialized(shallow,joint.problem,{},g::serialize_evidence(no.evidence)).status==p::Status::Checked);
    auto empty=joint.domain;
    empty.targets.back().categories.front().rules.clear();
    g::Plan empty_plan(p::Theory{},empty,2);
    auto empty_result=g::solve(empty_plan,joint.problem);
    CHECK(empty_result.evidence.infeasible&&empty_result.evidence.refutations.empty());
    CHECK(g::replay(empty_plan,joint.problem,g::Cost{},empty_result.evidence).status==p::Status::Checked);
    CHECK(g::replay(plan,joint.problem,g::Cost{},empty_result.evidence).status==p::Status::Error);
    auto bad_query=joint.problem;
    bad_query.calls.back().target=empty.targets.size();
    CHECK(g::solve(empty_plan,bad_query).diagnostic.status==p::Status::Error);
    CHECK(g::replay(empty_plan,bad_query,g::Cost{},empty_result.evidence).status==p::Status::Error);
    // Invalid inverse-semantics hints and fake models cannot admit a term.
    g::Strategy strategy;
    strategy.witnesses.push_back([](const auto&,const auto&,const auto&){return std::vector<g::Candidate>{{p::Term::truth(true),p::Term::truth(true)}};});
    strategy.counterexample=[](const auto&,const auto&){return std::optional<p::Values>(p::Values{});};
    strategy.witnesses.push_back(g::root_witness(0,2,[&](const auto&,const auto&){
        return std::vector<std::vector<p::Term>>{{joint.domain.targets[0].formals.front()}};
    }));
    CHECK(g::solve(plan,joint.problem,{},strategy).evidence.optimal);
    // A replayed SMT model can refute a tuple outside the sampled domain.
    // Disabling the default model search must leave this tuple unresolved.
    auto wide=g::parse_joint_sygus(R"(
      (synth-fun f ((a (_ BitVec 65))) Bool ((B Bool (false))))
      (declare-var x (_ BitVec 65))
      (assume (= x (_ bv42 65)))
      (constraint (f x)) (check-synth)
    )");
    g::Plan wide_plan(p::Theory{},wide.domain,1);
    auto wide_result=g::solve(wide_plan,wide.problem);
    CHECK(wide_result.diagnostic.status==p::Status::Checked&&wide_result.evidence.infeasible&&
          wide_result.evidence.refutations.size()==1);
    CHECK(g::replay(wide_plan,wide.problem,{},wide_result.evidence).status==p::Status::Checked);
    g::Strategy override_models;
    override_models.counterexample=[](const auto&,const auto&){return std::optional<p::Values>{};};
    auto no_model=g::solve(wide_plan,wide.problem,{},override_models);
    CHECK(no_model.diagnostic.status==p::Status::Unknown&&!no_model.evidence.infeasible);
    auto scalar_joint=g::parse_joint_sygus(R"(
      (synth-fun f ((a Int)) Bool ((B Bool (false))))
      (declare-var x Int)
      (assume (or (= x 42) (= x 43)))
      (constraint (f x)) (check-synth)
    )");
    g::Plan scalar_joint_plan(p::Theory{},scalar_joint.domain,1);
    auto scalar_joint_result=g::solve(scalar_joint_plan,scalar_joint.problem);
    CHECK(scalar_joint_result.evidence.infeasible&&scalar_joint_result.evidence.refutations.size()==1);
    CHECK(g::replay(scalar_joint_plan,scalar_joint.problem,{},scalar_joint_result.evidence).status==p::Status::Checked);
    CHECK(!g::solve(scalar_joint_plan,scalar_joint.problem,{},override_models).evidence.infeasible);
    g::Strategy capped;capped.max_candidates=1;
    CHECK(g::solve(plan,joint.problem,{},capped).diagnostic.status==p::Status::ResourceLimit);
    g::Strategy first;first.optimize=false;first.order=g::Order::Lexical;
    auto first_result=g::solve(plan,joint.problem,{},first);
    CHECK(first_result.evidence.candidate&&!first_result.evidence.optimal);
    // User-defined semantic operator over a named sort. Equality reflexivity
    // is checked in HOL without pretending to have a model for that sort.
    auto t=p::Theory{}.with_sort("State");
    auto state=p::Type::named("State"),arrow=p::Type::arrow(state,state);
    auto ident=p::Term::bind(p::Op::Lambda,state,p::Term::bound(0,state));
    t=t.with_definition("identityState",ident);
    auto param=p::Term::free("state",state),hole=p::Term::free("hole",state);
    auto apply=p::binary(p::Op::Apply,p::Term::constant("identityState",arrow),hole);
    g::Domain domain{{{"step","S",{param},{{"S",state,{{param,{}},{apply,{{hole,"S"}}}}}}}}};
    g::Plan named(t,domain,2);
    auto output=p::Term::free("out",state);
    g::Problem problem{{param},{{0,output,{param}}},{{},p::equal(output,param)}};
    auto named_result=g::solve(named,problem);
    CHECK(named_result.evidence.candidate&&g::verify(named,problem,*named_result.evidence.candidate,*named_result.evidence.proof));
    namespace m=g::models;
    p::Budget budget;
    auto I=p::Type::integer(),B=p::Type::boolean();
    auto rec=m::record({p::integer(7),p::Term::truth(false)},I,budget);
    CHECK(p::normalize(t,m::field(rec,{I,B},0,budget),budget)==p::integer(7));
    auto variant=m::variant({I,B},0,p::integer(7),I,budget);
    auto n=p::Term::free("n",I),flag=p::Term::free("flag",B);
    auto selected=m::call(variant,{p::lambda(n,n,budget),p::lambda(flag,p::integer(0),budget)},budget);
    CHECK(p::normalize(t,selected,budget)==p::integer(7));
    auto seq=m::sequence({p::integer(2),p::integer(3)},I,I,budget);
    auto acc=p::Term::free("acc",I);
    auto step=p::lambda(n,p::lambda(acc,p::binary(p::Op::Add,n,acc),budget),budget);
    auto fold=m::call(seq,{step,p::integer(0)},budget);
    auto expected=p::binary(p::Op::Add,p::integer(2),p::binary(p::Op::Add,p::integer(3),p::integer(0)));
    CHECK(p::normalize(t,fold,budget)==expected);
    CHECK(p::normalize(t,m::compose(ident,ident,state,budget),budget)==ident);
    auto relation=p::lambda(param,p::lambda(hole,p::equal(param,hole),budget),budget);
    auto composed=m::compose_relation(relation,relation,state,budget);
    t.validate(composed,budget);
    auto inverse_result=p::Term::free("inverse_result",I);
    g::Rule inverse_rule{p::binary(p::Op::Add,n,p::integer(1)),{}};
    auto inverse=p::equal(inverse_rule.semantics,inverse_result);
    auto inverse_claim=p::Judgment{{},p::equal(inverse,inverse)};
    auto inverse_proof=s::default_verifier()(t,inverse_claim,{},{});
    CHECK(inverse_proof&&g::verify_inverse(t,inverse_rule,inverse_result,inverse,*inverse_proof));
    CHECK(!g::verify_inverse(t,inverse_rule,inverse_result,p::Term::truth(true),*inverse_proof));
    // Semantic translation evidence is checked against an exact equality.
    const auto body=named_result.evidence.candidate->front();
    auto equality=p::Judgment{{},p::equal(body,body)};
    auto equal_proof=s::default_verifier()(t,equality,{},{});
    CHECK(equal_proof&&g::verify_translation(named,problem,*named_result.evidence.candidate,*named_result.evidence.proof,{body},{*equal_proof}));
    CHECK(!g::verify_translation(named,problem,*named_result.evidence.candidate,*named_result.evidence.proof,
          {p::binary(p::Op::Apply,p::Term::constant("identityState",arrow),body)},{*equal_proof}));
    // Directly replay the legacy optimum wire and reject tampering.
    auto old=s::parse_sygus(R"(
        (synth-fun f ((a Int) (b Int)) Int ((I Int (a b (+ I I)))))
        (declare-var x Int) (declare-var y Int)
        (constraint (= (f (f x y) x) (+ (+ x y) x)))
        (constraint (= (f y x) (+ y x))) (check-synth)
    )");
    auto r=s::cegis(p::Theory{},old.query);
    CHECK(r.candidate&&r.proof);
    auto min=s::certify_exhaustive(p::Theory{},old.query,r.candidate->depth(),r.candidate,r.proof,r.counterexamples);
    CHECK(min.diagnostic.status==p::Status::Checked);
    auto legacy=s::serialize_exhaustive(min.evidence);
    CHECK(s::replay_exhaustive(p::Theory{},old.query,legacy).status==p::Status::Checked);
    CHECK(s::replay_exhaustive(p::Theory{},old.query,legacy+"x").status==p::Status::Error);
    hp::Language language{"Calc","expr",{{"expr",p::Type::integer()}},{}};
    hp::Constructor signature{"Plus","expr",{{"a","Int"},{"b","Int"}},p::integer(0)};
    auto material=s::materialize(p::Theory{},old.query,r,language,signature);
    (void)material.model.check(material.law,{});
    // A standalone plan factory is generated for a separate compiler test.
    if(argc==2){std::ofstream f(argv[1]);f<<g::emit_cpp(plan,"test");CHECK(f.good());}
    std::cout<<"general synthesis, joint SyGuS, cost evidence, staging, translation and nested materialization passed\n";
}
