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
    fair.rows.back().erase(0);CHECK(check_fair_ctl(g,j,af,fair).status==p::Status::Error);
    CHECK(certify_fair_ctl(g,Justice{{}},eg).rows.back().empty());
    CHECK(certify_fair_ctl(g,Justice{{}},af).rows.back()==States({0,1,2,3}));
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
    }
    std::cout<<"generalized Büchi fairness: SCC and independent nested fixpoint checks passed\n";
}
