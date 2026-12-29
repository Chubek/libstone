#include "Algorithms/Resolution/Resolution.hpp"
#include <iostream>
namespace a=Henpeck::algorithms::resolution;
namespace p=Firestone::proof;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    p::Theory t;t=t.with_sort("U");auto u=p::Type::named("U"),bool_=p::Type::boolean();
    t=t.with_constant("a",u).with_constant("P",p::Type::arrow(u,bool_)).with_constant("Q",p::Type::arrow(u,bool_));
    auto v=p::Term::free("v",u),c=p::Term::constant("a",u);
    auto P=p::Term::constant("P",p::Type::arrow(u,bool_)),Q=p::Term::constant("Q",p::Type::arrow(u,bool_));
    auto pv=p::apply(P,v),qv=p::apply(Q,v),pc=p::apply(P,c),qc=p::apply(Q,c);
    p::Budget b;auto implication=p::forall(v,p::implies(pv,qv),b);
    p::Judgment j{{implication,pc},qc};
    auto proof=p::run_tactic(a::tactic(),t,j);
    CHECK(proof&&p::Kernel().check(t,*proof));
    auto conjunction=p::forall(v,p::conjunction(pv,p::negate(qv)),b);
    j={{conjunction,qc},p::Term::truth(false)};
    proof=p::run_tactic(a::tactic(),t,j);CHECK(proof&&p::Kernel().check(t,*proof));
    auto iff=p::forall(v,p::equal(pv,qv),b);
    j={{iff,qc},pc};proof=p::run_tactic(a::tactic(),t,j);CHECK(proof&&p::Kernel().check(t,*proof));
    CHECK(!p::run_tactic(a::tactic(),t,{{implication,qc},pc}));
    CHECK(!p::run_tactic(a::tactic(),t,{{pv,p::negate(pc)},p::Term::truth(false)})); // free v must not be universally closed
    auto existential=p::abstract(p::Op::Exists,v,pv,b);
    CHECK(!p::run_tactic(a::tactic(),t,{{existential},pc}));
    j={{implication,pc,existential,pv},qc};
    proof=p::run_tactic(a::tactic(),t,j);
    CHECK(proof&&proof->claim==j&&p::Kernel().check(t,*proof));
    auto distributed=p::disjunction(p::conjunction(pc,qc),p::conjunction(p::negate(pc),p::negate(qc)));
    auto cnf=a::clausify(distributed,true,b,{});
    CHECK(cnf.size()==2); // two tautological clauses dropped
    bool limited=false;try{a::clausify(distributed,true,b,{2,1});}catch(const p::Error& e){limited=e.status()==p::Status::ResourceLimit;}CHECK(limited);
    auto caps=a::Caps{};
    caps.clauses=0;
    CHECK(a::clausify(p::Term::truth(true),true,b,caps).empty());
    limited=false;
    try{a::clausify(p::Term::truth(false),true,b,caps);}catch(const p::Error& e){limited=e.status()==p::Status::ResourceLimit;}
    CHECK(limited);
    std::cout<<"checked universal CNF and closed-goal resolution replay passed\n";
}
