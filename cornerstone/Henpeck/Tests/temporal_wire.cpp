#include "Algorithms/ModelChecking/TemporalWire.hpp"
#include <iostream>
using namespace henpeck::algorithms::model_checking;
using K=CTL::Kind;
namespace p=Firestone::proof;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
template<class F> bool rejects(F f){try{f();return false;}catch(const p::Error&){return true;}}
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
        CHECK(rejects([&]{deserialize_ctl(g,q,bytes+"x");}));
        CHECK(rejects([&]{deserialize_ctl(g,q,bytes.substr(0,bytes.size()-1));}));
        auto altered=g;altered.initial={1};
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
    auto moved=std::move(q);(void)moved;
    if(q.args().empty())CHECK(rejects([&]{henpeck::logics::ModelChecker(g).satisfying(q);}));
    std::cout<<"finite CTL and safety wire/HOL replay passed\n";
}
