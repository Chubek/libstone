#include "Algorithms/Sequent/ClassicalLK.hpp"
#include <iostream>
namespace a=henpeck::algorithms::sequent::lk;
namespace p=Firestone::proof;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    p::Theory t;auto P=p::Term::free("P",p::Type::boolean()),Q=p::Term::free("Q",P.type());
    auto U=p::Type::named("U");t=t.with_sort("U");
    auto f=p::Term::free("f",p::Type::arrow(U,P.type())),x=p::Term::free("x",U);
    auto g=p::Term::free("g",p::Type::arrow(U,U));
    p::Budget b;
    auto atom=p::apply(f,x),all=p::abstract(p::Op::Forall,x,atom,b),ex=p::abstract(p::Op::Exists,x,atom,b);
    auto compound=p::apply(f,p::apply(g,x));
    std::vector<a::Sequent> sequents{
        {{},{P,p::negate(P)}},{{p::conjunction(P,Q)},{P,Q}},
        {{p::disjunction(P,Q)},{P,Q}},{{p::implies(P,Q),P},{Q}},
        {{all},{atom}},{{atom},{ex}},{{all},{ex}},
        {{all},{compound}},{{compound},{ex}},
        {{ex},{p::negate(all),ex}},
        {{},{p::implies(p::implies(p::implies(P,Q),P),P)}},
        {{},{p::abstract(p::Op::Forall,x,p::implies(atom,atom),b)}},
        {{p::abstract(p::Op::Exists,x,p::conjunction(atom,p::negate(atom)),b)},{}}
    };
    for(const auto& s:sequents){
        auto r=a::Search(t).prove(s);
        if(!r.certificate)std::cerr<<"sequent "<<&s-sequents.data()<<": "<<r.detail<<"\n";
        CHECK(r.certificate&&r.derivation&&p::Kernel().check(t,*r.certificate));
        auto cert=a::replay(t,s,*r.derivation);
        CHECK(cert.claim.assumptions==s.left);
        CHECK(cert.claim.conclusion==a::disjunction(s.right,b));
        auto forged=*r.derivation;forged.nodes[forged.root].sequent.left.insert(Q);
        if(!s.left.count(Q)){bool rejected=false;try{a::replay(t,s,forged);}catch(const p::Error&){rejected=true;}CHECK(rejected);}
    }
    CHECK(!a::Search(t).prove({{P},{Q}}).certificate);
    auto options=henpeck::algorithms::sequent::Options{};
    options.witness_limit=0;
    auto limited=a::Search(t,options).prove({{all},{compound}});
    CHECK(limited.status==p::Status::ResourceLimit&&!limited.certificate);
    CHECK(a::Search(t,options).prove({{P},{P}}).certificate);
    p::Policy denied;denied.allow_classical=false;
    CHECK(!a::Search(t,{},denied).prove(sequents.front()).certificate);
    // Exact eigenvariable condition: an existing free x cannot be used to
    // derive a universal succedent from a premise containing f(x).
    a::Derivation forged{{{a::Rule::Initial,{{atom},{atom}},{},{},{}},
                            {a::Rule::ForallR,{{atom},{all}},{0},all,x}},1};
    bool rejected=false;try{a::replay(t,{{atom},{all}},forged);}catch(const p::Error&){rejected=true;}CHECK(rejected);
    std::cout<<"multiple succedent LK proof search and all quantifier rules replayed\n";
}
