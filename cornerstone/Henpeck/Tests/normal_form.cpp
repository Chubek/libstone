#include "Extraction/Normalize.hpp"
#include <iostream>
namespace p=Firestone::proof;
namespace dt=p::dtt;
namespace ind=Henpeck::inductive;
namespace ex=Henpeck::extraction;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    auto nat=dt::nat(),z=dt::zero(),one=dt::succ(z);
    // Dependent function: its result type specializes to the exact input.
    auto motive=dt::sigma(nat,dt::id(nat,dt::var(0),dt::var(1)));
    auto term=dt::lam(nat,dt::Expr::make(dt::Kind::Pair,{motive,dt::var(0),dt::refl(nat,dt::var(0))}));
    auto type=dt::pi(nat,motive);
    auto checked=dt::Checker().check(term,type);
    CHECK(checked);
    auto normal=ex::normal_form(*checked.checked,{one});
    CHECK(ex::verify_normal_form(*checked.checked,{one},normal));
    CHECK(!ex::verify_normal_form(*checked.checked,{z},normal));
    auto v=dt::check_serialized(normal.value);
    CHECK(v&&ex::natural_witness(*v.checked).value==1);
    auto fake=normal;fake.identity=normal.value;
    CHECK(!ex::verify_normal_form(*checked.checked,{one},fake));
    auto sig=ind::Signature::admit({{"Unit",0}},{{"unit",0,{},{}}});
    auto ctor=ind::construct(0);
    auto f=dt::lam(nat,ctor);
    auto cf=ind::Checker(sig).check(f,dt::pi(nat,ind::family(0)));CHECK(cf);
    auto nf=ex::normal_form(*cf.checked,{z});
    CHECK(ex::verify_normal_form(*cf.checked,{z},nf));
    CHECK(!ex::verify_normal_form(*cf.checked,{one},nf));
    auto other=ind::Signature::admit({{"Other",0}},{{"other",0,{},{}}});
    auto alt=ind::Checker(other).check(f,dt::pi(nat,ind::family(0)));CHECK(alt);
    CHECK(!ex::verify_normal_form(*alt.checked,{z},nf));
    auto tiny=p::Limits{};tiny.steps=1;
    CHECK(!ex::verify_normal_form(*cf.checked,{z},nf,tiny));
    std::cout<<"dependent application and constructor normalization certificates passed\n";
}
