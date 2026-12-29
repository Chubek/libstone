#include "SymbolicExecution.hpp"
#include <iostream>
#include <random>
namespace s=henpeck::algorithms::symbolic_execution;
namespace p=Firestone::proof;
using C=s::Command;
static unsigned checks=0;
#define CHECK(x) do{++checks;if(!(x)){std::cerr<<"symbolic test line "<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    p::Theory t;
    auto x=p::Term::free("x",p::Type::bits(2)),y=p::Term::free("y",p::Type::bits(2));
    auto flag=p::Term::free("flag",p::Type::boolean());
    auto b0=p::bits(0,2),b1=p::bits(1,2),b2=p::bits(2,2),b3=p::bits(3,2);
    auto nonzero=p::negate(p::equal(x,b0));
    auto yes=p::Term::truth(true),no=p::Term::truth(false);
    s::Program good{{x,flag},yes,C::sequence({
        C::branch(flag,C::assign(x,b2),C::assign(x,b3)),
        C::check(nonzero)
    }),nonzero};
    auto plan=s::plan(t,good);
    CHECK(plan.exits.size()==2);
    CHECK(plan.obligations.size()==5); // two assertions, two exits, one WP
    CHECK(plan.exits[0].condition.count(flag)==1);
    CHECK(plan.exits[1].condition.count(p::negate(flag))==1);
    auto verified=s::verify(t,good);
    CHECK(verified.status==p::Status::Checked);
    CHECK(s::check_report(t,good,verified).status==p::Status::Checked);
    auto forged=verified;forged.generated.exits.clear();
    CHECK(s::check_report(t,good,forged).status==p::Status::Error);
    forged=verified;forged.certificates.pop_back();
    CHECK(s::check_report(t,good,forged).status==p::Status::Error);
    forged=verified;forged.certificates[0].claim.conclusion=no;
    CHECK(s::check_report(t,good,forged).status==p::Status::Error);
    CHECK(s::check_report(t,good,verified,s::Mode::Paths).status==p::Status::Error);
    // Sequential assignment uses a simultaneous expression substitution,
    // preserving the old y in x even when y itself is changed.
    s::Program seq{{x,y},yes,C::sequence({C::assign(x,y),C::assign(y,b0)}),yes};
    auto v=s::plan(t,seq,s::Mode::Paths);
    CHECK(v.exits.size()==1&&v.exits[0].store.at(x)==y&&v.exits[0].store.at(y)==b0);
    // Branch and assertion failure produce actual, independently replayed
    // traces rather than reporting abstract solver paths as executions.
    s::Program unsafe{{x,flag},yes,C::sequence({
        C::branch(flag,C::assign(x,b0),C::assign(x,b3)),
        C::check(nonzero)
    }),yes};
    auto bad=s::verify(t,unsafe);
    CHECK(bad.status==p::Status::Counterexample&&bad.witness.has_value());
    CHECK(bad.witness->execution.outcome==s::Outcome::AssertionFailure);
    CHECK(s::check_report(t,unsafe,bad).status==p::Status::Counterexample);
    auto w=*bad.witness;w.input.insert_or_assign(flag,p::Integer(0));
    CHECK(s::check_witness(t,unsafe,w).status==p::Status::Error);
    w=*bad.witness;w.execution.trace.clear();
    CHECK(s::check_witness(t,unsafe,w).status==p::Status::Error);
    s::Program bad_post{{x},yes,C::assign(x,b0),nonzero};
    auto bp=s::verify(t,bad_post);CHECK(bp.status==p::Status::Counterexample&&bp.witness->execution.outcome==s::Outcome::PostconditionFailure);
    // Annotated loop: unsigned finite scalar, invariant bound and exit.
    auto le=[&](auto a,auto b){return p::binary(p::Op::BvUle,a,b);};
    auto lt=[&](auto a,auto b){return p::binary(p::Op::BvUlt,a,b);};
    auto add=[&](auto a,auto b){return p::binary(p::Op::Add,a,b);};
    auto loop=C::loop(lt(x,b3),le(x,b3),C::assign(x,add(x,b1)));
    s::Program countdown{{x,y},p::equal(x,b0),loop,p::equal(x,b3)};
    auto lp=s::plan(t,countdown);
    CHECK(lp.exits.size()==1&&lp.exits[0].summarized);
    CHECK(lp.exits[0].store.at(y)==y&&lp.exits[0].store.at(x).symbol().find("$se.havoc.")==0);
    CHECK(lp.obligations.size()==6); // entry preservation exit plus 3 WP
    auto loop_proof=s::verify(t,countdown);
    CHECK(loop_proof.status==p::Status::Checked);
    CHECK(s::check_report(t,countdown,loop_proof).status==p::Status::Checked);
    auto execution=s::execute(t,countdown,{{x,p::Integer(0)},{y,p::Integer(2)}});
    CHECK(execution.outcome==s::Outcome::Normal&&execution.state.at(x)==p::Integer(3)&&execution.state.at(y)==p::Integer(2));
    CHECK(s::execute(t,countdown,{{x,p::Integer(0)},{y,p::Integer(2)}},{},2).outcome==s::Outcome::Exhausted);
    // A real failure after more than one loop iteration must be replayed
    // from a legal initial state; an arbitrary havoc model is insufficient.
    s::Program loop_bad{{x},p::equal(x,b0),
        C::loop(lt(x,b3),yes,C::sequence({C::assign(x,add(x,b1)),C::check(lt(x,b2))})),yes};
    auto lb=s::verify(t,loop_bad);
    CHECK(lb.status==p::Status::Counterexample&&lb.witness->execution.outcome==s::Outcome::AssertionFailure);
    CHECK(lb.witness->input.at(x)==p::Integer(0));
    CHECK(s::check_report(t,loop_bad,lb).status==p::Status::Counterexample);
    unsigned iterations=0;for(auto event:lb.witness->execution.trace)if(event.event==s::Event::LoopEnter)++iterations;
    CHECK(iterations==2);
    // Exact integer linear reasoning, not just finite bitblasting.
    auto z=p::Term::free("z",p::Type::integer());
    auto izero=p::integer(0),ione=p::integer(1);
    auto ile=[](auto a,auto b){return p::binary(p::Op::Le,a,b);};
    s::Program ints{{z},ile(izero,z),C::assign(z,add(z,ione)),ile(ione,z)};
    auto integer_proof=s::verify(t,ints);
    CHECK(integer_proof.status==p::Status::Checked);
    CHECK(s::check_report(t,ints,integer_proof).status==p::Status::Checked);
    // Invalid annotation on a concrete safe program is not an unsafe trace.
    s::Program weak{{x},yes,C::loop(no,no,C::skip()),yes};
    auto weak_result=s::verify(t,weak);
    CHECK((weak_result.status==p::Status::Unknown||weak_result.status==p::Status::ResourceLimit)&&!weak_result.witness);
    // Bounded mode proves that every reachable loop head at the bound exits.
    // The invariant remains well-typed but is not assumed or required to hold.
    const auto bounded=s::Mode::BoundedPaths;
    const auto engine=henpeck::solvers::Engine::standard();
    s::Program counter{{x},p::equal(x,b0),
        C::loop(lt(x,b3),no,C::assign(x,add(x,b1))),p::equal(x,b3)};
    auto bounded_proof=s::verify(t,counter,engine,bounded,{},10000,3);
    CHECK(bounded_proof.status==p::Status::Checked&&bounded_proof.unroll==3);
    CHECK(s::check_report(t,counter,bounded_proof,bounded,{},10000,3).status==p::Status::Checked);
    auto other_theory=t.with_constant("unused",p::Type::boolean());
    CHECK(s::check_report(other_theory,counter,bounded_proof,bounded,{},10000,3).status==p::Status::Error);
    CHECK(s::check_report(t,counter,bounded_proof,bounded,{},10000,2).status==p::Status::Error);
    const auto& bounded_plan=bounded_proof.generated;
    CHECK(bounded_plan.exits.size()==4&&bounded_plan.obligations.size()==5);
    const auto& cutoff=bounded_plan.obligations.front();
    CHECK(cutoff.origin==s::Origin::LoopBound&&cutoff.location.empty()&&!cutoff.summarized);
    CHECK(cutoff.trace.size()==6&&cutoff.trace.back().event==s::Event::Assign);
    CHECK(!bounded_plan.exits.back().summarized&&bounded_plan.exits.back().trace.back().event==s::Event::LoopExit);
    forged=bounded_proof;forged.generated.obligations.erase(forged.generated.obligations.begin());
    forged.certificates.erase(forged.certificates.begin());
    CHECK(s::check_report(t,counter,forged,bounded,{},10000,3).status==p::Status::Error);
    forged=bounded_proof;forged.certificates[0].claim.conclusion=yes;
    CHECK(s::check_report(t,counter,forged,bounded,{},10000,3).status==p::Status::Error);
    forged=bounded_proof;forged.unroll=2;
    CHECK(s::check_report(t,counter,forged,bounded,{},10000,2).status==p::Status::Error);
    auto short_bound=s::verify(t,counter,engine,bounded,{},10000,2);
    CHECK((short_bound.status==p::Status::Unknown||short_bound.status==p::Status::ResourceLimit)&&!short_bound.witness);
    CHECK(s::verify(t,weak,engine,bounded).status==p::Status::Checked); // guard false at zero iterations
    CHECK(s::verify(t,good,engine,s::Mode::Paths,{},10000,1).status==p::Status::Error);
    auto small_nodes=p::Limits{};small_nodes.nodes=4;
    CHECK(s::verify(t,counter,engine,bounded,small_nodes,10000,5).status==p::Status::ResourceLimit);
    CHECK(s::check_report(t,counter,bounded_proof,bounded,small_nodes,10000,3).status==p::Status::ResourceLimit);
    auto shallow=p::Limits{};shallow.depth=2;
    s::Program deep_store{{x},yes,C::sequence({
        C::assign(x,add(x,b1)),C::assign(x,add(x,b1))
    }),yes};
    CHECK(s::verify(t,deep_store,engine,s::Mode::Paths,shallow).status==p::Status::ResourceLimit);
    // Nested loop activations have their own count, including repeated
    // invocations of the same inner loop on different outer iterations.
    s::Program nested{{x,flag},p::equal(x,b0),C::loop(lt(x,b2),no,C::sequence({
        C::assign(flag,yes),C::loop(flag,no,C::assign(flag,no)),C::assign(x,add(x,b1))
    })),p::conjunction(p::equal(x,b2),p::negate(flag))};
    auto nested_proof=s::verify(t,nested,engine,bounded,{},10000,2);
    CHECK(nested_proof.status==p::Status::Checked);
    CHECK(s::check_report(t,nested,nested_proof,bounded,{},10000,2).status==p::Status::Checked);
    const s::Location inner_point{0,1};
    CHECK(std::any_of(nested_proof.generated.obligations.begin(),nested_proof.generated.obligations.end(),
        [&](const s::Obligation& ob){return ob.origin==s::Origin::LoopBound&&ob.location==inner_point;}));
    // A real failure beyond the expansion bound can still be found by
    // concrete probing. A cutoff model itself does not establish a failure.
    auto bounded_bad=s::verify(t,loop_bad,engine,bounded);
    CHECK(bounded_bad.status==p::Status::Counterexample&&bounded_bad.witness.has_value());
    CHECK(s::check_report(t,loop_bad,bounded_bad,bounded).status==p::Status::Counterexample);
    CHECK(bounded_bad.witness->execution.trace==lb.witness->execution.trace);
    // A diverging program has no terminating postcondition failure; the
    // verifier proves partial correctness, not a termination theorem.
    s::Program divergent{{x},yes,C::loop(yes,yes,C::skip()),no};
    CHECK(s::verify(t,divergent).status==p::Status::Checked);
    CHECK(s::execute(t,divergent,{{x,p::Integer(0)}},{},10).outcome==s::Outcome::Exhausted);
    s::Program invalid{{x},yes,C::assign(y,b2),yes};
    CHECK(s::verify(t,invalid).status==p::Status::Error);
    auto bad_type=s::execute(t,bad_post,{{x,p::Integer(7)}});
    CHECK(bad_type.outcome==s::Outcome::Invalid);
    auto malformed=C::check(yes);
    auto original=std::move(malformed);
    if(malformed.terms().empty()){
        s::Program moved_from{{},yes,std::move(malformed),yes};
        CHECK(s::verify(t,moved_from).status==p::Status::Error);
        CHECK(s::execute(t,moved_from,{}).outcome==s::Outcome::Invalid);
    }
    CHECK(s::verify(t,s::Program{{},yes,std::move(original),yes}).status==p::Status::Checked);
    std::vector<C> long_trace(20,C::check(yes));
    long_trace.push_back(C::check(no));
    s::Program many_checks{{},yes,C::sequence(std::move(long_trace)),yes};
    s::Witness replay{{},s::execute(t,many_checks,{})};
    CHECK(s::check_witness(t,many_checks,replay).status==p::Status::Counterexample);
    auto small_bytes=p::Limits{};small_bytes.bytes=64;
    CHECK(s::check_witness(t,many_checks,replay,small_bytes).status==p::Status::ResourceLimit);
    auto tiny=p::Limits{};tiny.steps=4;
    CHECK(s::verify(t,good,henpeck::solvers::Engine::standard(),s::Mode::Both,tiny).status==p::Status::ResourceLimit);
    // Independent scalar oracle for acyclic branch-and-assignment programs.
    std::mt19937 rng(358421);
    for(unsigned n=0;n<100;++n){
        unsigned a=rng()%4,b=rng()%4,threshold=rng()%4;
        bool invert=rng()%2;
        auto aval=p::bits(a,2),bval=p::bits(b,2),th=p::bits(threshold,2);
        auto guard=invert?p::negate(flag):flag;
        s::Program prog{{x,flag},yes,C::sequence({
            C::branch(guard,C::assign(x,add(x,aval)),C::assign(x,add(x,bval))),
            C::check(le(x,th))
        }),nonzero};
        auto pp=s::plan(t,prog);
        bool any_failure=false;
        for(unsigned in=0;in<4;++in)for(unsigned f=0;f<2;++f){
            unsigned result=(in+((bool(f)!=invert)?a:b))%4;
            bool failed_assert=result>threshold;
            bool failed_post=!failed_assert&&result==0;
            any_failure|=failed_assert||failed_post;
            p::Values values{{x,p::Integer(in)},{flag,p::Integer(f)}};
            auto ex=s::execute(t,prog,values);
            CHECK(ex.outcome==(failed_assert?s::Outcome::AssertionFailure:failed_post?s::Outcome::PostconditionFailure:s::Outcome::Normal));
            CHECK(ex.state.at(x)==p::Integer(result));
            unsigned active=0;
            for(const auto& path:pp.exits){
                p::Budget budget;
                bool holds=true;for(const auto& cond:path.condition)holds&=!p::evaluate(cond,values,budget).is_zero();
                if(holds){++active;CHECK(p::evaluate(path.store.at(x),values,budget)==p::Integer(result));}
            }
            CHECK(active==(failed_assert?0u:1u));
            // WP condition must agree with direct safety for all finite inputs.
            const auto& wp=pp.obligations.back();
            CHECK(wp.origin==s::Origin::WeakestPrecondition);
            p::Budget budget;
            CHECK((!p::evaluate(wp.judgment.conclusion,values,budget).is_zero())==(!failed_assert&&!failed_post));
        }
        if(n<20){
            auto report=s::verify(t,prog);
            CHECK(report.status==(any_failure?p::Status::Counterexample:p::Status::Checked));
            CHECK(s::check_report(t,prog,report).status==report.status);
        }
    }
    std::cout<<checks<<" symbolic execution/WP checks passed\n";
}
