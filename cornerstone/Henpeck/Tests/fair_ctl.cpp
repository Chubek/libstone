#include "Algorithms/ModelChecking/FairCTL.hpp"
#include <iostream>
#include <random>
namespace m=henpeck::algorithms::model_checking;
namespace p=Firestone::proof;
using K=m::CTL::Kind;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    using namespace m;
    Kripke g{{{1,2},{1},{3},{2}},{0},{{"p",{0,2,3}},{"q",{2}},{"r",{3}}}};
    Justice j{{2},{3}};
    auto af=CTL::unary(K::AF,CTL::atom("q")),eg=CTL::unary(K::EG,CTL::atom("p"));
    auto fair=certify_fair_ctl(g,j,af);
    CHECK(fair.status==p::Status::Checked&&fair.rows.back()==States({0,1,2,3}));
    CHECK(certify_fair_ctl(g,j,eg).rows.back()==States({0,2,3}));
    auto au=CTL::binary(K::AU,CTL::atom("p"),CTL::atom("q"));
    CHECK(certify_fair_ctl(g,j,au).rows.back()==States({0,1,2,3}));
    auto bytes=serialize_fair_ctl(g,j,af,fair);
    CHECK(deserialize_fair_ctl(g,j,af,bytes).rows==fair.rows);
    bool rejected=false;try{deserialize_fair_ctl(g,Justice{{1}},af,bytes);}catch(const p::Error&){rejected=true;}CHECK(rejected);
    auto limits=p::Limits{};limits.nodes=6;
    rejected=false;
    try{(void)deserialize_fair_ctl(g,j,af,bytes,limits);}
    catch(const p::Error& e){rejected=e.status()==p::Status::ResourceLimit;}
    CHECK(rejected); // Two rows and their members exceed the combined limit.
    fair.rows.back().erase(0);CHECK(check_fair_ctl(g,j,af,fair).status==p::Status::Error);
    CHECK(certify_fair_ctl(g,Justice{{}},eg).rows.back().empty());
    CHECK(certify_fair_ctl(g,Justice{{}},af).rows.back()==States({0,1,2,3}));
    Kripke singleton{{{0}},{0},{}};
    auto truth=CTL::truth();
    const std::string fair_v1="HPFCTL1;18:1;1;0;1;0;0;1;0:0;1;1;0;";
    CHECK(serialize_fair_ctl(singleton,{},truth,deserialize_fair_ctl(singleton,{},truth,fair_v1))==fair_v1);

    // Both justice sets require passing through the same hub. A simple cycle
    // is not enough; the walk repeats the hub inside a single loop.
    Kripke hub{{{1},{2,3},{1},{1},{4}},{0},{{"p",{0,1,2,3}},{"q",{2,3}}}};
    Justice visits{{2},{3}};
    auto guard=CTL::binary(K::And,CTL::atom("p"),CTL::unary(K::EF,CTL::atom("q")));
    auto witness=witness_fair_eg(hub,visits,guard,0);
    CHECK(witness.diagnostic.status==p::Status::Checked&&witness.lasso);
    CHECK(witness.lasso->path==std::vector<State>({0,1,2,1,3,1})&&witness.lasso->loop_start==1);
    CHECK(check_fair_eg_lasso(hub,visits,guard,0,*witness.lasso).status==p::Status::Checked);
    CHECK(check_fair_eg_lasso(hub,visits,guard,0,{{0,1,2,1},1}).status==p::Status::Error);
    CHECK(check_fair_eg_lasso(hub,Justice{{0},{2}},CTL::truth(),0,{{0,1,2,1},1}).status==p::Status::Error);
    CHECK(check_fair_eg_lasso(hub,visits,guard,0,{{0,1,2,3,1},1}).status==p::Status::Error);
    CHECK(check_fair_eg_lasso(hub,visits,guard,0,{{0,1,2,1,3,1},5}).status==p::Status::Error);
    CHECK(check_fair_eg_lasso(hub,visits,guard,0,{{0,1,2,1,3,1,2},1}).status==p::Status::Error);
    CHECK(check_fair_eg_lasso(hub,visits,guard,0,{{0,1,8,1,3,1},1}).status==p::Status::Error);
    CHECK(check_fair_eg_lasso(hub,visits,CTL::atom("q"),0,*witness.lasso).status==p::Status::Error);
    CHECK(witness_fair_eg(hub,visits,guard,4).diagnostic.status==p::Status::Counterexample);
    CHECK(witness_fair_eg(hub,visits,guard,5).diagnostic.status==p::Status::Error);
    CHECK(witness_fair_eg(hub,Justice{{}},CTL::truth(),0).diagnostic.status==p::Status::Counterexample);
    auto self=witness_fair_eg(hub,{},CTL::truth(),4);
    CHECK(self.diagnostic.status==p::Status::Checked&&self.lasso&&self.lasso->path==std::vector<State>({4,4}));
    auto portable=serialize_fair_eg_lasso(hub,visits,guard,0,*witness.lasso);
    const auto decoded=deserialize_fair_eg_lasso(hub,visits,guard,0,portable);
    CHECK(decoded.path==witness.lasso->path&&decoded.loop_start==witness.lasso->loop_start);
    CHECK(serialize_fair_eg_lasso(hub,visits,guard,0,decoded)==portable);
    const auto rejects_lasso=[&](const Kripke& graph,const Justice& justice,const CTL& q,State start,
                                  const std::string& input,p::Limits lim={}){
        try{(void)deserialize_fair_eg_lasso(graph,justice,q,start,input,lim);}
        catch(const p::Error& e){return e.status();}
        return p::Status::Checked;
    };
    auto altered_hub=hub;altered_hub.initial={1};
    CHECK(rejects_lasso(altered_hub,visits,guard,0,portable)==p::Status::Error);
    CHECK(rejects_lasso(hub,Justice{{3},{2}},guard,0,portable)==p::Status::Error);
    CHECK(rejects_lasso(hub,visits,CTL::truth(),0,portable)==p::Status::Error);
    CHECK(rejects_lasso(hub,visits,guard,1,portable)==p::Status::Error);
    CHECK(rejects_lasso(hub,visits,guard,0,portable+"x")==p::Status::Error);
    CHECK(rejects_lasso(hub,visits,guard,0,portable.substr(0,portable.size()-1))==p::Status::Error);
    auto missing_justice=portable;
    missing_justice[missing_justice.size()-4]='2'; // Replace the only visit to 3 with another visit to 2.
    CHECK(rejects_lasso(hub,visits,guard,0,missing_justice)==p::Status::Error);
    limits=p::Limits{};limits.bytes=portable.size()-1;
    CHECK(rejects_lasso(hub,visits,guard,0,portable,limits)==p::Status::ResourceLimit);
    limits=p::Limits{};limits.steps=1;
    CHECK(witness_fair_eg(hub,visits,guard,0,limits).diagnostic.status==p::Status::ResourceLimit);
    CHECK(check_fair_eg_lasso(hub,visits,guard,0,decoded,limits).status==p::Status::ResourceLimit);
    // Repeated justice constraints need not restrict the accepted path language,
    // but the explicit witness may hit its length limit over alternating visits.
    Justice alternating{{2},{3},{2},{3},{2},{3}};
    limits=p::Limits{};limits.nodes=10;
    CHECK(witness_fair_eg(hub,alternating,CTL::truth(),0,limits).diagnostic.status==p::Status::ResourceLimit);

    std::mt19937 rng(43);
    for(unsigned i=0;i<120;++i){
        Kripke a;const unsigned n=1+rng()%6;a.successors.resize(n);a.initial={0};States labels,justice;
        for(unsigned s=0;s<n;++s){
            a.successors[s]={rng()%n,rng()%n};
            if(rng()%2)labels.insert(s);
            if(rng()%2)justice.insert(s);
        }
        a.labels["p"]=labels;
        for(auto k:{K::AX,K::EX,K::AG,K::EG,K::AF,K::EF,K::Not}){
            auto q=CTL::unary(k,CTL::atom("p"));auto proof=certify_fair_ctl(a,{},q);
            CHECK(proof.status==p::Status::Checked&&proof.rows.back()==henpeck::logics::ModelChecker(a).satisfying(q));
            CHECK(certify_fair_ctl(a,Justice{justice},q).status==p::Status::Checked);
        }
        Justice multiple{justice,labels};
        auto atom=CTL::atom("p");
        auto table=certify_fair_ctl(a,multiple,CTL::unary(K::EG,atom));
        CHECK(table.status==p::Status::Checked);
        for(State s=0;s<n;++s){
            auto candidate=witness_fair_eg(a,multiple,atom,s);
            if(table.rows.back().count(s)){
                CHECK(candidate.diagnostic.status==p::Status::Checked&&candidate.lasso);
                CHECK(check_fair_eg_lasso(a,multiple,atom,s,*candidate.lasso).status==p::Status::Checked);
            }else CHECK(candidate.diagnostic.status==p::Status::Counterexample&&!candidate.lasso);
        }
    }
    std::cout<<"generalized Büchi fairness: SCC and independent nested fixpoint checks passed\n";
}
