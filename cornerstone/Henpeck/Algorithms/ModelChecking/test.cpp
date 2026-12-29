#include "CTLReplay.hpp"
#include <iostream>
#include <random>
namespace m=henpeck::algorithms::model_checking;
namespace p=Firestone::proof;
static unsigned checks=0;
#define CHECK(x) do{++checks;if(!(x)){std::cerr<<"model check test line "<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    using namespace m;
    using K=CTL::Kind;
    // 0 is initial and absorbing; states 2,3 reach bad 4 but are unreachable.
    // 1 reaches 0. PDR should block 2,3 in a single generalized cube or
    // through obligations, then prove safety without forward reach enumeration.
    Kripke g{{{0},{0},{4},{4},{4},{4},{4},{4}},{0},{{"p",{0,1,2,3}},{"q",{0}}}};
    States safe{0,1,2,3};
    auto r=pdr(g,safe);
    CHECK(r.evidence.status==p::Status::Checked);
    CHECK(check(g,safe,r.evidence).status==p::Status::Checked);
    CHECK(r.stats.blocked_cubes>0&&r.stats.generalized_bits>0&&r.stats.pushed_clauses>0);
    CHECK(r.evidence.invariant==States({0,1}));
    auto forged=r.evidence;forged.invariant.insert(2);CHECK(check(g,safe,forged).status==p::Status::Error);
    forged=r.evidence;forged.invariant.erase(0);CHECK(check(g,safe,forged).status==p::Status::Error);
    // Genuine HOL certificates independently replayed.
    auto hol=prove_invariant(g,safe,r.evidence);
    CHECK(hol.status==p::Status::Checked);
    CHECK(henpeck::logics::check_safety(g,safe,hol).status==p::Status::Checked);
    auto other_edges=g;other_edges.successors[1]={2};
    CHECK(check(other_edges,safe,r.evidence).status==p::Status::Error);
    CHECK(prove_invariant(other_edges,safe,r.evidence).status==p::Status::Error);
    CHECK(henpeck::logics::check_safety(other_edges,safe,hol).status==p::Status::Error);
    CHECK(check(g,{0},r.evidence).status==p::Status::Error);
    Kripke single{{{0}},{0},{}};
    Evidence single_invariant{p::Status::Checked,{0},{}};
    auto bitblast_limits=p::Limits{};bitblast_limits.assignments=1;
    auto bitblast=prove_invariant(single,{0},single_invariant,bitblast_limits);
    CHECK(bitblast.status==p::Status::Checked&&bitblast.certificates.size()==3);
    CHECK(bitblast.certificates[1].nodes.front().rule==p::Rule::BitBlastRUP);
    CHECK(henpeck::logics::check_safety(single,{0},bitblast,bitblast_limits).status==p::Status::Checked);
    p::Budget validation;
    const auto validated=m::safety_detail::replay(g,safe,r.evidence,validation);
    CHECK(validated.status==p::Status::Checked);
    auto bridge_limit=p::Limits{};bridge_limit.steps=validation.used();
    const auto limited_bridge=prove_invariant(g,safe,r.evidence,bridge_limit);
    CHECK(limited_bridge.status==p::Status::ResourceLimit&&limited_bridge.certificates.empty());
    // Recursive blocking predecessor reaches the real initial state.
    Kripke unsafe{{{1},{2},{3},{3}},{0},{{"p",{0,1,2}}}};
    auto wrong=pdr(unsafe,{0,1,2});
    CHECK(wrong.evidence.status==p::Status::Counterexample);
    CHECK(wrong.evidence.trace==std::vector<State>({0,1,2,3}));
    CHECK(check(unsafe,{0,1,2},wrong.evidence).status==p::Status::Counterexample);
    forged=wrong.evidence;forged.trace[1]=99;CHECK(check(unsafe,{0,1,2},forged).status==p::Status::Error);
    forged=wrong.evidence;forged.trace.pop_back();CHECK(check(unsafe,{0,1,2},forged).status==p::Status::Error);
    auto missing_edge=unsafe;missing_edge.successors[1]={1};
    CHECK(check(missing_edge,{0,1,2},wrong.evidence).status==p::Status::Error);
    CHECK(check(unsafe,{0,1,2,3},wrong.evidence).status==p::Status::Error);
    forged=wrong.evidence;forged.invariant={0};
    CHECK(check(unsafe,{0,1,2},forged).status==p::Status::Error);
    auto long_trace=p::Limits{};long_trace.nodes=4;
    forged={p::Status::Counterexample,{}, {0,1,2,3,3}};
    CHECK(check(unsafe,{0,1,2},forged,long_trace).status==p::Status::ResourceLimit);
    // The shallow witness does not need the over-budget reverse index.
    Kripke shallow{{{1},{1,1,1}},{0},{}};
    auto index_limit=p::Limits{};index_limit.nodes=2;
    auto shallow_result=pdr(shallow,{0},index_limit);
    CHECK(shallow_result.evidence.status==p::Status::Counterexample);
    CHECK(shallow_result.evidence.trace==std::vector<State>({0,1}));
    auto tiny=p::Limits{};tiny.steps=1;CHECK(pdr(g,safe,tiny).evidence.status==p::Status::ResourceLimit);
    auto broken=g;broken.successors[0]={99};CHECK(pdr(broken,safe).evidence.status==p::Status::Error);
    // CTL AF and EG differ on cycles; a spurious fixed point is rejected.
    auto f=CTL::unary(K::AF,CTL::atom("q"));
    auto cert=certify_ctl(g,f);
    CHECK(cert.status==p::Status::Checked&&cert.rows.back().satisfying==States({0,1}));
    CHECK(check_ctl(g,f,cert).status==p::Status::Checked);
    auto initial=check_ctl_initial(g,f,cert);
    CHECK(initial.diagnostic.status==p::Status::Checked&&!initial.failing_initial);
    auto other_initial=g;other_initial.initial={0,2,3};
    CHECK(check_ctl(other_initial,f,cert).status==p::Status::Checked);
    initial=check_ctl_initial(other_initial,f,cert);
    CHECK(initial.diagnostic.status==p::Status::Counterexample&&initial.failing_initial==2);
    auto relabeled=g;relabeled.labels["q"]={1};
    initial=check_ctl_initial(relabeled,f,cert);
    CHECK(initial.diagnostic.status==p::Status::Error&&!initial.failing_initial);
    auto redirected=g;redirected.successors[1]={4};
    CHECK(check_ctl(redirected,f,cert).status==p::Status::Error);
    CHECK(check_ctl(g,CTL::unary(K::EF,CTL::atom("p")),cert).status==p::Status::Error);
    p::Budget ctl_replay;
    (void)m::ctl_detail::replay(g,f,cert,ctl_replay);
    auto no_initial_steps=p::Limits{};no_initial_steps.steps=ctl_replay.used();
    CHECK(check_ctl(g,f,cert,no_initial_steps).status==p::Status::Checked);
    initial=check_ctl_initial(g,f,cert,no_initial_steps);
    CHECK(initial.diagnostic.status==p::Status::ResourceLimit&&!initial.failing_initial);
    auto bad=cert;bad.rows.back().iterations.pop_back();CHECK(check_ctl(g,f,bad).status==p::Status::Error);
    bad=cert;bad.rows.pop_back();CHECK(check_ctl(g,f,bad).status==p::Status::Error);
    bad=cert;bad.rows.push_back({});CHECK(check_ctl(g,f,bad).status==p::Status::Error);
    bad=cert;bad.rows.front().iterations.push_back({});CHECK(check_ctl(g,f,bad).status==p::Status::Error);
    bad=cert;bad.rows.back().iterations.resize(g.successors.size()+2);
    CHECK(check_ctl(g,f,bad).status==p::Status::Error);
    auto depth_limit=p::Limits{};depth_limit.depth=1;
    CHECK(certify_ctl(g,f,depth_limit).status==p::Status::ResourceLimit);
    CHECK(check_ctl(g,f,cert,depth_limit).status==p::Status::ResourceLimit);
    auto cell_limit=p::Limits{};cell_limit.nodes=g.successors.size();
    CHECK(certify_ctl(g,f,cell_limit).status==p::Status::ResourceLimit);
    CHECK(check_ctl(g,f,cert,cell_limit).status==p::Status::ResourceLimit);
    auto source=CTL::unary(K::EX,CTL::truth());
    auto moved=std::move(source);
    CHECK(certify_ctl(g,moved).status==p::Status::Checked);
    if(source.args().empty()){
        CHECK(certify_ctl(g,source).status==p::Status::Error);
        CTLEvidence forged_ctl{p::Status::Checked,{{{}, {}}},{}};
        CHECK(check_ctl(g,source,forged_ctl).status==p::Status::Error);
    }
    auto eg=CTL::unary(K::EG,CTL::atom("p"));
    auto greatest=certify_ctl(g,eg);
    CHECK(greatest.rows.back().satisfying==States({0,1}));
    auto spurious=greatest;spurious.rows.back().iterations={States{}};spurious.rows.back().satisfying.clear();
    CHECK(check_ctl(g,eg,spurious).status==p::Status::Error); // empty also is a fixed point, but not greatest
    for(auto op:{K::EX,K::AX,K::EF,K::AF,K::EG,K::AG,K::Not}){
        auto query=CTL::unary(op,CTL::atom("p"));auto proof=certify_ctl(g,query);
        CHECK(check_ctl(g,query,proof).status==p::Status::Checked);
        CHECK(proof.rows.back().satisfying==henpeck::logics::ModelChecker(g).satisfying(query));
    }
    for(auto op:{K::EU,K::AU,K::And,K::Or}){
        auto query=CTL::binary(op,CTL::atom("p"),CTL::atom("q"));auto proof=certify_ctl(g,query);
        CHECK(check_ctl(g,query,proof).status==p::Status::Checked);
        CHECK(proof.rows.back().satisfying==henpeck::logics::ModelChecker(g).satisfying(query));
    }
    auto both=CTL::binary(K::And,CTL::unary(K::AG,CTL::atom("p")),CTL::unary(K::EF,CTL::atom("q")));
    auto c=certify_ctl(g,both);
    CHECK(check_ctl(g,both,c).status==p::Status::Checked&&c.rows.back().satisfying==States({0,1}));
    Kripke branches{{{1,2},{1},{2}},{0},{{"guard",{0,2}},{"goal",{1}}}};
    auto some_until=CTL::binary(K::EU,CTL::atom("guard"),CTL::atom("goal"));
    auto all_until=CTL::binary(K::AU,CTL::atom("guard"),CTL::atom("goal"));
    const auto eu=certify_ctl(branches,some_until),au=certify_ctl(branches,all_until);
    CHECK(eu.status==p::Status::Checked&&eu.rows.back().satisfying==States({0,1}));
    CHECK(au.status==p::Status::Checked&&au.rows.back().satisfying==States({1}));
    CHECK(check_ctl_initial(branches,some_until,eu).diagnostic.status==p::Status::Checked);
    CHECK(check_ctl_initial(branches,all_until,au).failing_initial==0);
    // Compare 300 deterministic small nondeterministic graphs with an
    // independent worklist reachability oracle and existing CTL evaluator.
    std::mt19937 rng(12345);
    for(unsigned n=0;n<300;++n){
        const unsigned sz=1+rng()%8;
        Kripke a; States prop;
        a.successors.resize(sz);
        for(unsigned s=0;s<sz;++s){
            if(rng()%2)prop.insert(s);
            if(rng()%5==0)a.initial.insert(s);
            auto count=1+rng()%3;for(unsigned e=0;e<count;++e)a.successors[s].push_back(rng()%sz);
        }
        if(a.initial.empty())a.initial.insert(rng()%sz);
        a.labels["p"]=prop;
        States visited=a.initial;std::vector<State> work(visited.begin(),visited.end());
        for(std::size_t i=0;i<work.size();++i)for(auto d:a.successors[work[i]])if(visited.insert(d).second)work.push_back(d);
        bool good=std::includes(prop.begin(),prop.end(),visited.begin(),visited.end());
        auto ans=pdr(a,prop);
        CHECK(ans.evidence.status==(good?p::Status::Checked:p::Status::Counterexample));
        CHECK(check(a,prop,ans.evidence).status==ans.evidence.status);
        auto q=CTL::unary(K::AG,CTL::unary(K::EF,CTL::atom("p")));
        auto ev=certify_ctl(a,q);
        CHECK(check_ctl(a,q,ev).status==p::Status::Checked);
        CHECK(ev.rows.back().satisfying==henpeck::logics::ModelChecker(a).satisfying(q));
    }
    std::cout<<checks<<" model checking/PDR checks passed\n";
}
