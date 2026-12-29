#include "Core/Session.hpp"
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr << "failed " << #x << '\n'; return 1; } } while(false)
int main(){
    using namespace henpeck;
    Session s;
    auto p=lp::Term::free("p",lp::Type::boolean());
    lp::Judgment j{{},lp::implies(p,p)};
    auto candidate=lp::run_tactic(s.tactic("auto"),s.theory(),j);
    CHECK(candidate);
    s.admit("id",j,*candidate);
    CHECK(s.proofs().at("id").theorem.judgment()==j);
    auto prior=s;
    s.sort("New");
    CHECK(s.revision()>prior.revision());
    CHECK(s.use("id",j));
    CHECK(s.theory().identity()!=prior.theory().identity());
    CHECK(!s.use("id",{{},p}));
    bool bad=false;
    try{s.admit("fake",{{},p},*candidate);}catch(const lp::Error&){bad=true;}
    CHECK(bad && !s.proofs().count("fake"));
    bad=false; try{s.admit("old",j,*candidate);}catch(const lp::Error&){bad=true;}
    CHECK(bad);
    s.axiom("A",lp::Term::truth(false));
    auto false_goal=lp::Judgment{{},lp::Term::truth(false)};
    auto forged=lp::certificate(s.theory(),{{lp::Rule::Axiom,{},{},"A"}},0,false_goal);
    bad=false; try{s.admit("false",false_goal,forged);}catch(const lp::Error&){bad=true;}
    CHECK(bad);
    Session trusted(lp::Logic::ClassicalHOL,lp::Policy{{"A"},true});
    trusted.axiom("A",lp::Term::truth(false));
    trusted.sort("New");
    trusted.admit("false",false_goal,forged);
    CHECK(trusted.proofs().at("false").theorem.status()==lp::Status::AxiomDependent);
    std::cout << "session: checked snapshots and policy passed\n";
}
