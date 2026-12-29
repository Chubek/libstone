#include "EGraph.hpp"
#include <iostream>
namespace fp=Firestone::proof;
namespace eg=henpeck::algorithms::egraph;
#define CHECK(x) do{if(!(x)){std::cerr<<"failed "<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    fp::Theory theory;auto ty=fp::Type::integer();
    auto f=fp::Term::free("f",fp::Type::arrow(ty,ty));
    auto g=fp::Term::free("g",fp::Type::arrow(ty,ty));
    auto F=[&](fp::Term t){return fp::apply(f,t);};
    auto G=[&](fp::Term t){return fp::apply(g,t);};
    auto plus=[](fp::Term a,fp::Term b){return fp::binary(fp::Op::Add,a,b);};
    auto x=fp::Term::bound(0,ty),y=fp::Term::bound(1,ty);
    auto a=fp::Term::free("a",ty),b=fp::Term::free("b",ty),c=fp::Term::free("c",ty);
    auto eq=fp::Term::bind(fp::Op::Forall,ty,fp::equal(F(plus(x,x)),x));
    fp::Context context{eq,fp::equal(a,b)};fp::Budget budget;
    eg::EGraph graph(theory,context);
    graph.add(eg::Equation::assumption(theory,eq,context,budget),eg::Directions::Forward);
    auto root=graph.add(F(plus(a,b))),target=graph.add(a);
    auto saturated=graph.saturate();
    CHECK(saturated.status==eg::SaturationStatus::Saturated);
    CHECK(graph.equivalent(root,target));
    auto extracted=graph.extract(root);
    CHECK(extracted.cost==1&&fp::Kernel().check(theory,extracted.proof));
    CHECK(extracted.term==a||extracted.term==b);
    CHECK(!graph.explain(root,graph.add(c)));
    auto forged=extracted.proof;forged.claim.conclusion=fp::equal(a,c);
    CHECK(!fp::Kernel().check(theory,forged));
    bool bad=false;try{eg::Equation::admit(theory,forged,context,budget);}catch(const fp::Error&){bad=true;}CHECK(bad);
    // A nonorientable equation is useful for equality saturation.
    auto commute=fp::Term::bind(fp::Op::Forall,ty,fp::Term::bind(fp::Op::Forall,ty,fp::equal(plus(x,y),plus(y,x))));
    fp::Context commutative{commute};
    eg::EGraph reorder(theory,commutative);
    reorder.add(eg::Equation::assumption(theory,commute,commutative,budget));
    auto ab=reorder.add(plus(a,b)),ba=reorder.add(plus(b,a));
    CHECK(reorder.saturate().status==eg::SaturationStatus::Saturated);
    CHECK(reorder.equivalent(ab,ba)&&reorder.explain(ab,ba));
    // Cost extraction recombines representatives never present in input.
    fp::Context reduction{fp::equal(F(F(a)),b)};
    eg::EGraph combined(theory,reduction);
    auto expensive=combined.add(G(F(F(a))));
    auto best=combined.extract(expensive);
    CHECK(best.term==G(b)&&fp::Kernel().check(theory,best.proof));
    // Cycles in e-classes do not invalidate positive-cost extraction.
    eg::EGraph cyclic(theory,{fp::equal(F(a),a)});
    auto cyclic_root=cyclic.add(F(F(a)));
    CHECK(cyclic.extract(cyclic_root).term==a);
    // Bidirectional expansion explicitly reports cap exhaustion.
    auto expand=fp::Term::bind(fp::Op::Forall,ty,fp::equal(F(x),F(G(x))));
    fp::Context expanding{expand};
    eg::EGraph limited(theory,expanding,{}, {},{32,12,1000});
    limited.add(eg::Equation::assumption(theory,expand,expanding,budget));
    limited.add(F(a));
    CHECK(limited.saturate().status==eg::SaturationStatus::NodeLimit);
    auto p=eg::tactic()(theory,{commutative,fp::equal(plus(a,b),plus(b,a))},{},{});
    CHECK(p&&fp::Kernel().check(theory,*p));
    std::cout<<"checked e-class matching, saturation, rebuilding, cost extraction and limits passed\n";
}
