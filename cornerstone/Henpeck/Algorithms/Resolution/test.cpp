#include "Resolution.hpp"
#include <iostream>
#include <stdexcept>
#include <random>
using namespace Henpeck::algorithms::resolution;
#define CHECK(x) do{if(!(x))throw std::runtime_error("check failed line "+std::to_string(__LINE__));}while(0)
int main(){
    auto S=Type::named("S"), B=Type::boolean();
    p::Theory t=p::Theory{}.with_sort("S").with_constant("a",S).with_constant("b",S)
        .with_constant("f",Type::arrow(S,S)).with_constant("P",Type::arrow(S,B)).with_constant("Q",Type::arrow(S,B));
    auto x=Term::free("x",S), y=Term::free("y",S), a=Term::constant("a",S), z=Term::constant("b",S);
    auto f=[&](Term v){return p::apply(Term::constant("f",Type::arrow(S,S)),v);};
    auto pred=[&](const std::string& n,Term v){return p::apply(Term::constant(n,Type::arrow(S,B)),v);};
    p::Budget ub;
    CHECK(!unify(x,f(x),ub));CHECK(!unify(x,p::integer(1),ub));
    auto mgu=unify(f(x),f(a),ub);CHECK(mgu&&mgu->at(x)==a);
    CHECK(!unify(a,z,ub));
    auto check_proof=[&](const std::vector<Clause>& input){
        auto r=saturate(t,input);if(!r.certificate)std::cerr<<r.detail<<'\n';
        CHECK(r.status==p::Status::Checked&&r.certificate);
        CHECK(replay(t,input,*r.certificate));
        auto hol=hol_refutation(t,input,*r.certificate);
        CHECK(hol&&p::Kernel().check(t,*hol));
        auto forged=*r.certificate;forged.steps[forged.root].i=99999;
        CHECK(!replay(t,input,forged));
        return *r.certificate;
    };
    auto res=check_proof({{{false,pred("P",x)},{true,pred("Q",f(x))}},{{true,pred("P",a)}},{{false,pred("Q",f(a))}}});
    CHECK(std::any_of(res.steps.begin(),res.steps.end(),[](const Step& s){return s.rule==Rule::Resolve;}));
    auto fact=check_proof({{{true,pred("P",x)},{true,pred("P",y)}},{{false,pred("P",a)}}});
    CHECK(std::any_of(fact.steps.begin(),fact.steps.end(),[](const Step& s){return s.rule==Rule::Factor;}));
    auto eq=check_proof({{{true,p::equal(f(x),x)}},{{true,pred("P",f(a))}},{{false,pred("P",a)}}});
    CHECK(std::any_of(eq.steps.begin(),eq.steps.end(),[](const Step& s){return s.rule==Rule::Superpose;}));
    auto eqr=check_proof({{{false,p::equal(f(x),f(a))}}});
    CHECK(eqr.steps[eqr.root].rule==Rule::EqualityResolve);
    // Multi-literal superposition (not merely unconditional rewriting), with
    // negative predicate target and nested curried applications.
    auto conditional=check_proof({{{true,p::equal(f(x),x)},{true,pred("Q",a)}},
                                  {{false,pred("Q",a)}},{{true,pred("P",a)}},{{false,pred("P",f(a))}}});
    CHECK(std::any_of(conditional.steps.begin(),conditional.steps.end(),[](const Step& s){return s.rule==Rule::Superpose;}));
    auto satisfiable=saturate(t,{{{true,pred("P",a)}}});
    CHECK(satisfiable.status==p::Status::Unknown&&!satisfiable.certificate);
    p::Limits l;l.steps=1;
    CHECK(saturate(t,{{{true,pred("P",a)}}},l).status==p::Status::ResourceLimit);
    CHECK(saturate(t,{{{true,p::implies(Term::truth(true),Term::truth(false))}}}).status==p::Status::Error);
    CHECK(!hol_refutation(t,{{{true,pred("P",a)}},{{false,pred("P",a)}}},res));
    p::Budget hb;
    auto universal=p::forall(x,p::disjunction(pred("Q",f(x)),p::negate(pred("P",x))),hb);
    auto vacuous=p::forall(y,pred("P",a),hb);
    p::Judgment goal{{universal,vacuous,p::negate(pred("Q",f(a)))},Term::truth(false)};
    auto direct=tactic()(t,goal,p::Policy{},p::Limits{});
    CHECK(direct&&p::Kernel().check(t,*direct));
    CHECK(!tactic()(t,goal,p::Policy{{},false},p::Limits{}));
    // Independent truth table for generated ground clause sets.
    p::Theory propositional;
    std::vector<Term> atoms;
    for(int i=0;i<3;++i){
        auto name="r"+std::to_string(i);
        propositional=propositional.with_constant(name,B);
        atoms.push_back(Term::constant(name,B));
    }
    std::mt19937 gen(2026);
    for(int sample=0;sample<160;++sample){
        std::vector<Clause> cs;
        std::vector<std::vector<std::pair<int,bool>>> oracle;
        for(unsigned n=0,nmax=1+gen()%7;n<nmax;++n){
            Clause c;std::vector<std::pair<int,bool>> raw;
            for(unsigned k=0,kmax=1+gen()%3;k<kmax;++k){
                int v=int(gen()%3);bool polarity=(gen()%2)!=0;
                c.push_back({polarity,atoms[static_cast<std::size_t>(v)]});raw.emplace_back(v,polarity);
            }
            cs.push_back(c);oracle.push_back(raw);
        }
        bool satisfiable=false;
        for(int assignment=0;assignment<8;++assignment){
            bool model=true;for(const auto& c:oracle){bool clause=false;for(const auto& l:c)clause|=((assignment&(1<<l.first))!=0)==l.second;model&=clause;}satisfiable|=model;
        }
        auto r=saturate(propositional,cs);
        CHECK((r.status==p::Status::Checked)==!satisfiable);
        if(r.certificate){CHECK(replay(propositional,cs,*r.certificate));CHECK(hol_refutation(propositional,cs,*r.certificate));}
    }
    std::cout<<"resolution, factoring, negative equality, superposition and HOL replay; 160 independent truth-table comparisons passed\n";
}
