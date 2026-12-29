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
    // Recursive blocking predecessor reaches the real initial state.
    Kripke unsafe{{{1},{2},{3},{3}},{0},{{"p",{0,1,2}}}};
    auto wrong=pdr(unsafe,{0,1,2});
    CHECK(wrong.evidence.status==p::Status::Counterexample);
    CHECK(wrong.evidence.trace==std::vector<State>({0,1,2,3}));
    CHECK(check(unsafe,{0,1,2},wrong.evidence).status==p::Status::Counterexample);
    forged=wrong.evidence;forged.trace[1]=99;CHECK(check(unsafe,{0,1,2},forged).status==p::Status::Error);
    forged=wrong.evidence;forged.trace.pop_back();CHECK(check(unsafe,{0,1,2},forged).status==p::Status::Error);
    auto tiny=p::Limits{};tiny.steps=1;CHECK(pdr(g,safe,tiny).evidence.status==p::Status::ResourceLimit);
    auto broken=g;broken.successors[0]={99};CHECK(pdr(broken,safe).evidence.status==p::Status::Error);
    // CTL AF and EG differ on cycles; a spurious fixed point is rejected.
    auto f=CTL::unary(K::AF,CTL::atom("q"));
    auto cert=certify_ctl(g,f);
    CHECK(cert.status==p::Status::Checked&&cert.rows.back().satisfying==States({0,1}));
    CHECK(check_ctl(g,f,cert).status==p::Status::Checked);
    auto bad=cert;bad.rows.back().iterations.pop_back();CHECK(check_ctl(g,f,bad).status==p::Status::Error);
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
