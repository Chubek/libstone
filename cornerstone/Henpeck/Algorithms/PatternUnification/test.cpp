#include "PatternUnification.hpp"
#include <iostream>
#include <stdexcept>
using namespace Henpeck::algorithms::pattern;
#define CHECK(x) do{if(!(x))throw std::runtime_error("check failed line "+std::to_string(__LINE__));}while(0)
int main(){
    auto S=Type::named("S"),SS=Type::arrow(S,S),SSS=Type::arrow(S,SS);
    p::Theory t=p::Theory{}.with_sort("S").with_constant("f",SS).with_constant("g",SS)
        .with_constant("h",Type::arrow(SS,S)).with_constant("a",S);
    auto F=Term::free("F",SS),G=Term::free("G",SSS),H=Term::free("H",SSS);
    auto x=Term::free("x",S),y=Term::free("y",S),z=Term::free("z",S);
    auto ff=Term::constant("f",SS),gg=Term::constant("g",SS),hh=Term::constant("h",Type::arrow(SS,S)),aa=Term::constant("a",S);
    p::Budget b;
    auto ap=[&](Term a,Term c){return p::apply(a,c);};
    auto app2=[&](Term a,Term c,Term d){return ap(ap(a,c),d);};
    auto lam=[&](Term a,Term c){return p::lambda(a,c,b);};
    auto lam2=[&](Term a,Term c,Term d){return lam(a,lam(c,d));};
    auto run=[&](Variables vars,std::vector<Equation> eqs){
        auto r=unify(t,vars,eqs);if(!r.solution)std::cerr<<r.detail<<'\n';
        CHECK(r.status==Status::Solved&&r.solution);
        CHECK(replay(t,vars,eqs,*r.solution));
        return *r.solution;
    };
    auto fr=run({F},{{lam(x,ap(F,x)),lam(x,ap(ff,x))}});
    CHECK(fr.bindings.count(F));CHECK(equivalent(t,fr.bindings.at(F),ff,b));
    auto forged=fr;forged.bindings.insert_or_assign(F,gg);
    CHECK(!replay(t,{F},{{lam(x,ap(F,x)),lam(x,ap(ff,x))}},forged));
    auto flexflex=run({G,H},{{lam2(x,y,app2(G,x,y)),lam2(x,y,app2(H,y,x))}});
    CHECK(flexflex.parameters.size()==1&&flexflex.bindings.size()==2);
    auto diagonal=run({G},{{lam2(x,y,app2(G,x,y)),lam2(x,y,app2(G,y,x))}});
    CHECK(diagonal.parameters.size()==1&&diagonal.parameters.begin()->type()==S);
    // F x = g(G x y) requires pruning G's dependency on y.
    auto pruned=run({F,G},{{lam2(x,y,ap(F,x)),lam2(x,y,ap(gg,app2(G,x,y)))}});
    CHECK(pruned.parameters.size()==1&&pruned.parameters.begin()->type()==SS&&pruned.bindings.size()==2);
    // Preserve local variables introduced under RHS binders.
    auto nested=run({F,G},{{lam(x,ap(F,x)),lam(x,ap(hh,lam(y,app2(G,y,x))))}});
    CHECK(nested.bindings.count(F)&&!nested.bindings.count(G));
    CHECK(unify(t,{F},{{lam2(x,y,ap(F,x)),lam2(x,y,y)}}).status==Status::Clash);
    CHECK(unify(t,{F},{{lam(x,ap(F,x)),lam(x,ap(ff,ap(F,x)))}}).status==Status::Clash);
    CHECK(unify(t,{F},{{lam(x,ap(F,ap(ff,x))),lam(x,x)}}).status==Status::OutsidePattern);
    CHECK(unify(t,{G},{{lam(x,app2(G,x,x)),lam(x,x)}}).status==Status::OutsidePattern);
    // Even a function-valued metavariable appearing eta-short must solve.
    auto eta=run({F},{{F,ff}});CHECK(equivalent(t,eta.bindings.at(F),ff,b));
    CHECK(equivalent(t,lam(x,ap(ff,x)),ff,b));
    CHECK(!equivalent(t,lam(x,ap(ff,x)),gg,b));
    // Transactional elaborator binding.
    p::Metavariables metas;auto m=metas.declare("m",SS);
    auto r=unify_into(t,metas,{{m,ff}});CHECK(r.solution&&metas.bindings().count(m));
    CHECK(equivalent(t,metas.finalize(m,b),ff,b));
    auto n=metas.declare("n",SS);
    auto old=metas.bindings();
    auto bad=unify_into(t,metas,{{lam(x,ap(n,x)),lam(x,aa)},{n,gg}});
    CHECK(bad.status==Status::Clash&&metas.bindings()==old);
    p::Limits tiny;tiny.steps=1;
    CHECK(unify(t,{F},{{F,ff}},tiny).status==Status::ResourceLimit);
    CHECK(!replay(t,{F},{{F,ff}},Solution{{{F,Term::bound(0,SS)}},{}}));
    // functional bound variables remain valid pattern spine arguments.
    auto fn=Term::free("fn",SS),Mf=Term::free("Mf",Type::arrow(SS,S));
    CHECK(run({Mf},{{lam(fn,ap(Mf,fn)),lam(fn,ap(fn,aa))}}).bindings.count(Mf));
    CHECK(run({Mf},{{lam(fn,ap(Mf,lam(x,ap(fn,x)))),lam(fn,ap(fn,aa))}}).bindings.count(Mf));
    // Multiple equations force an existing projection parameter to resolve.
    auto multiple=run({F,G},{{lam2(x,y,ap(F,x)),lam2(x,y,app2(G,x,y))},{F,ff}});
    CHECK(equivalent(t,multiple.bindings.at(F),ff,b));
    // Generate independent known unifiers: permutations of bound variable
    // arguments, terms built in the target signature, and multiple equations.
    // The chosen term is not supplied to the solver.
    for(unsigned i=0;i<128;++i){
        auto body=(i&1)?x:y;
        for(unsigned j=0;j<(i%7);++j)body=ap((i&(1u<<(j%7)))?ff:gg,body);
        if(i&8)body=aa;
        auto lhs=lam2(x,y,(i&16)?app2(G,x,y):app2(G,y,x));
        auto target=lam2(x,y,body);
        auto result=run({G},{{lhs,target}});
        CHECK(result.bindings.count(G)&&result.parameters.empty());
        auto tampered=result;tampered.bindings.insert_or_assign(G,lam2(x,y,ap(ff,body)));
        // Not necessarily all models distinguish f; syntactic beta-eta
        // equation replay must distinguish the changed rigid term.
        CHECK(!replay(t,{G},{{lhs,target}},tampered));
    }
    std::cout<<"Miller patterns, pruning, flex-flex, eta, transactional replay and 128 generated equations passed\n";
}
