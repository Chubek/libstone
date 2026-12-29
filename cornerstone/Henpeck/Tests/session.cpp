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
    lp::Limits no_nodes;
    no_nodes.nodes=0;
    Session limited(lp::Logic::ClassicalHOL,{},no_nodes);
    const lp::Judgment truth{{},lp::Term::truth(true)};
    auto one=lp::certificate(limited.theory(),{{lp::Rule::Truth}},0,truth);
    bad=false;
    try { limited.admit("truth",truth,std::move(one)); }
    catch(const lp::Error& e) { bad=e.status()==lp::Status::ResourceLimit; }
    CHECK(bad && limited.revision()==0 && limited.proofs().empty());

    lp::Limits one_node;
    one_node.nodes=1;
    Session reuse_limit(lp::Logic::ClassicalHOL,{},one_node);
    reuse_limit.admit("truth",truth,lp::certificate(reuse_limit.theory(),{{lp::Rule::Truth}},0,truth));
    reuse_limit.sort("Extra");
    auto reused=reuse_limit.use("truth",truth);
    CHECK(reused && reused->nodes.size()==1 && reused->theory_identity==reuse_limit.theory().identity());
    bad=false;
    try { (void)reuse_limit.use("truth",{{p},truth.conclusion}); }
    catch(const lp::Error& e) { bad=e.status()==lp::Status::ResourceLimit; }
    CHECK(bad && reuse_limit.proofs().size()==1);
    std::cout << "session: checked snapshots and policy passed\n";
}
