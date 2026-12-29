#include "Algorithms/ModelChecking/TemporalWire.hpp"
#include <iostream>
using namespace henpeck::algorithms::model_checking;
using K=CTL::Kind;
namespace p=Firestone::proof;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
template<class F> bool rejects(F f){try{f();return false;}catch(const p::Error&){return true;}}
template<class F> bool limited(F f){try{f();return false;}catch(const p::Error& e){return e.status()==p::Status::ResourceLimit;}}
int main(){
    Kripke g{{{1,2},{1},{2}},{0},{{"p",{0,1}},{"q",{1}}}};
    std::vector<CTL> qs{CTL::truth(),CTL::atom("p")};
    for(auto k:{K::Not,K::AX,K::EX,K::AG,K::EG,K::AF,K::EF})qs.push_back(CTL::unary(k,CTL::atom("p")));
    for(auto k:{K::And,K::Or,K::EU,K::AU})qs.push_back(CTL::binary(k,CTL::atom("p"),CTL::atom("q")));
    qs.push_back(CTL::unary(K::AG,CTL::unary(K::EF,CTL::atom("q"))));
    for(auto& q:qs){
        auto r=prove_ctl_hol(g,q);
        if(!r.proof)std::cerr<<r.detail<<"\n";
        CHECK(r.status==p::Status::Checked&&r.proof);
        CHECK(check_ctl_hol(g,q,r).status==p::Status::Checked);
        CHECK(r.evidence.rows.back().satisfying==henpeck::logics::ModelChecker(g).satisfying(q));
        auto bytes=serialize_ctl(g,q,r.evidence);
        auto decoded=deserialize_ctl(g,q,bytes);
        CHECK(serialize_ctl(g,q,decoded)==bytes);
        auto replayed=r;
        replayed.evidence=std::move(decoded);
        replayed.proof=p::deserialize(p::serialize(*r.proof));
        CHECK(check_ctl_hol(g,q,replayed).status==p::Status::Checked);
        CHECK(rejects([&]{deserialize_ctl(g,q,bytes+"x");}));
        CHECK(rejects([&]{deserialize_ctl(g,q,bytes.substr(0,bytes.size()-1));}));
        auto altered=g;altered.initial={1};
        CHECK(rejects([&]{deserialize_ctl(altered,q,bytes);}));
        altered=g;std::reverse(altered.successors[0].begin(),altered.successors[0].end());
        CHECK(rejects([&]{deserialize_ctl(altered,q,bytes);}));
        r.proof->claim.conclusion=p::Term::truth(true);
        CHECK(check_ctl_hol(g,q,r).status!=p::Status::Checked);
    }
    auto unsafe=pdr(g,{0,1}).evidence;
    CHECK(unsafe.status==p::Status::Counterexample);
    auto bytes=serialize_safety(g,{0,1},unsafe);
    CHECK(deserialize_safety(g,{0,1},bytes).trace==unsafe.trace);
    CHECK(rejects([&]{deserialize_safety(g,{0,1,2},bytes);}));
    auto safe=pdr(g,{0,1,2}).evidence;
    CHECK(deserialize_safety(g,{0,1,2},serialize_safety(g,{0,1,2},safe)).invariant==safe.invariant);
    auto q=CTL::unary(K::AG,CTL::atom("p"));
    auto lim=p::Limits{};lim.nodes=2;
    CHECK(prove_ctl_hol(g,q,lim).status==p::Status::ResourceLimit);
    auto steps=p::Limits{};
    for(auto count:{100u,250u,500u,1000u}){
        steps.steps=count;
        auto bounded=prove_ctl_hol(g,q,steps);
        CHECK(bounded.status==p::Status::ResourceLimit&&!bounded.proof);
    }
    p::Budget generation;
    (void)ctl_detail::Walk(g,generation).proof(q);
    steps.steps=generation.used();
    auto unfinished=prove_ctl_hol(g,q,steps);
    CHECK(unfinished.status==p::Status::ResourceLimit&&unfinished.evidence.status!=p::Status::Checked);
    const auto proof=prove_ctl_hol(g,q);
    CHECK(proof.status==p::Status::Checked);
    CHECK(check_ctl_initial(g,q,proof.evidence).diagnostic.status==p::Status::Counterexample);

    // Decode logical payload cells before allocating nested vectors and sets.
    p::Budget budget;
    std::string header="HPCTL1;";
    p::field(header,temporal_wire::identity(g,q,budget));
    lim.nodes=5;
    CHECK(limited([&]{deserialize_ctl(g,q,header+"4;2;",lim);}));
    CHECK(limited([&]{deserialize_ctl(g,q,header+"1;0;5;",lim);}));
    CHECK(rejects([&]{deserialize_ctl(g,q,header+"1;2;1;0;0;");}));
    CHECK(rejects([&]{deserialize_ctl(g,q,header+"1;2;0;0;0;");}));
    CHECK(rejects([&]{deserialize_ctl(g,q,header+"1;1;3;0;");}));
    CHECK(rejects([&]{deserialize_ctl(g,q,header+"01;");}));
    auto evidence=certify_ctl(g,q);
    auto artifact=serialize_ctl(g,q,evidence);
    lim=p::Limits{};lim.bytes=artifact.size()-1;
    CHECK(limited([&]{deserialize_ctl(g,q,artifact,lim);}));
    CHECK(limited([&]{serialize_ctl(g,q,evidence,lim);}));
    lim.bytes=artifact.size();
    CHECK(serialize_ctl(g,q,evidence,lim)==artifact);
    CHECK(deserialize_ctl(g,q,artifact,lim).status==p::Status::Checked);

    Kripke singleton{{{0}},{0},{}};
    auto truth=CTL::truth();
    const std::string ctl_v1="HPCTL1;16:1;1;0;1;0;0;1;0:1;1;0;0;";
    const std::string safe_v1="HPSAFE1;12:1;1;0;1;0;0;1;0;0;1;0;0;";
    CHECK(serialize_ctl(singleton,truth,deserialize_ctl(singleton,truth,ctl_v1))==ctl_v1);
    CHECK(serialize_safety(singleton,{0},deserialize_safety(singleton,{0},safe_v1))==safe_v1);
    lim=p::Limits{};lim.bytes=0;
    CHECK(limited([&]{ctl_hol_judgment(singleton,truth,{0},lim);}));
    for(unsigned i=0;i<256;++i)truth=CTL::unary(K::Not,std::move(truth));
    CHECK(certify_ctl(singleton,truth).status==p::Status::ResourceLimit);
    lim=p::Limits{};lim.depth=257;
    auto deep=certify_ctl(singleton,truth,lim);
    CHECK(deep.status==p::Status::Checked&&deep.rows.back().satisfying==States({0}));
    CHECK(henpeck::logics::ModelChecker(singleton,lim).satisfying(truth)==deep.rows.back().satisfying);
    CHECK(deserialize_ctl(singleton,truth,serialize_ctl(singleton,truth,deep,lim),lim).status==p::Status::Checked);

    Kripke loop{{{0,1},{1}},{0},{}};
    henpeck::logics::SafetyResult long_path;
    long_path.status=p::Status::Counterexample;
    long_path.reachability.counterexample={0,0,0,1};
    CHECK(henpeck::logics::check_safety(loop,{0},long_path).status==p::Status::Counterexample);
    lim=p::Limits{};lim.nodes=2;
    CHECK(henpeck::logics::check_safety(loop,{0},long_path,lim).status==p::Status::ResourceLimit);
    auto moved=std::move(q);(void)moved;
    if(q.args().empty())CHECK(rejects([&]{henpeck::logics::ModelChecker(g).satisfying(q);}));
    std::cout<<"finite CTL and safety wire/HOL replay passed\n";
}
