#include "Congruence.hpp"
#include <iostream>
#include <random>
namespace fp=Firestone::proof;
namespace cg=henpeck::algorithms::congruence;
#define CHECK(x) do{if(!(x)){std::cerr<<"failed "<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    auto t=fp::Type::integer(); auto f=fp::Term::free("f",fp::Type::arrow(t,t));
    auto app=[&](fp::Term a){return fp::apply(f,a);};
    auto a=fp::Term::free("a",t),b=fp::Term::free("b",t),c=fp::Term::free("c",t),d=fp::Term::free("d",t);
    fp::Theory theory;
    fp::Context ctx{fp::equal(a,b),fp::equal(b,c),fp::equal(app(c),d)};
    cg::Closure closure(theory,ctx);
    auto l=app(app(a)),r=app(d);
    auto cert=closure.explain(l,r);
    CHECK(cert && fp::Kernel().check(theory,*cert));
    CHECK(!closure.explain(a,d));
    auto forged=*cert;forged.claim.conclusion=fp::equal(a,d);
    CHECK(!fp::Kernel().check(theory,forged));
    bool denied=false;try{closure.merge(forged);}catch(const fp::Error&){denied=true;}CHECK(denied);
    auto p=fp::Term::free("P",fp::Type::arrow(t,fp::Type::boolean()));
    auto goal=fp::Judgment{{fp::equal(a,b),fp::apply(p,a)},fp::apply(p,b)};
    auto transported=cg::tactic()(theory,goal,{},{});
    CHECK(transported && fp::Kernel().check(theory,*transported));
    // Interleaved additions after rebuild exercise stale-signature removal.
    cg::Closure increment(theory,{fp::equal(a,b),fp::equal(c,d)});
    auto ca=increment.add(app(a)),cb=increment.add(app(b)),cc=increment.add(app(c));
    CHECK(increment.equivalent(ca,cb)&&!increment.equivalent(ca,cc));
    auto extra=fp::certificate(theory,{{fp::Rule::Refl,{}, {a}}},0,{{},fp::equal(a,a)});
    CHECK(!increment.merge(extra));
    CHECK(increment.equivalent(increment.add(app(c)),increment.add(app(d))));
    // Differential small equivalence relations against the original closure.
    std::mt19937 rng(624);
    std::vector<fp::Term> atoms{a,b,c,d};
    for(unsigned i=0;i<80;++i){
        fp::Context equations;
        for(unsigned j=0;j<4;++j){
            auto x=atoms[rng()%4],y=atoms[rng()%4];
            if(rng()%2)x=app(x);
            if(rng()%2)y=app(y);
            equations.insert(fp::equal(x,y));
        }
        auto x=app(atoms[rng()%4]),y=app(atoms[rng()%4]);
        fp::Judgment j{equations,fp::equal(x,y)};
        auto original=fp::CongruenceClosure(theory).prove(j);
        auto refined=cg::Closure(theory,equations).explain(x,y);
        CHECK(bool(original)==bool(refined));
        if(refined)CHECK(fp::Kernel().check(theory,*refined));
    }
    // A longer union chain stresses the separate proof forest and indexed
    // rebuild. An independent replay confirms transitivity through F(F(..)).
    std::vector<fp::Term> chain;
    for(std::size_t i=0;i<60;++i)chain.push_back(fp::Term::free("v"+std::to_string(i),t));
    fp::Context chain_eqs;
    for(std::size_t i=1;i<chain.size();++i)chain_eqs.insert(fp::equal(chain[i-1],chain[i]));
    cg::Closure many(theory,chain_eqs);
    auto long_cert=many.explain(app(app(chain.front())),app(app(chain.back())));
    CHECK(long_cert&&fp::Kernel().check(theory,*long_cert));
    // Explanations use scratch proof nodes and can replay an absent compound
    // repeatedly without consuming the persistent term or proof node caps.
    fp::Limits compact;compact.nodes=8;
    fp::Context equal_atoms{fp::equal(a,b)};
    cg::Closure query(theory,equal_atoms,{},compact);
    auto source=query.add(app(app(a)));
    auto absent=app(app(b));
    for(unsigned i=0;i<20;++i){
        CHECK(!query.explain_without_inserting(source,app(b)));
        auto evidence=query.explain_without_inserting(source,absent);
        CHECK(evidence&&fp::Kernel().check(theory,*evidence));
        CHECK(evidence->claim.conclusion==fp::equal(app(app(a)),absent));
        CHECK(evidence->claim.assumptions==equal_atoms&&!query.contains(absent)&&query.size()==5);
    }
    fp::Limits tight;tight.steps=1;
    denied=false;try{cg::Closure limited(theory,ctx,{},tight);}catch(const fp::Error& e){denied=e.status()==fp::Status::ResourceLimit;}CHECK(denied);
    std::cout<<"congruence explanation, incremental rebuild and 80 differential cases passed\n";
}
