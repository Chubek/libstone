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
    fake=normal;fake.value+='!';
    CHECK(!ex::verify_normal_form(*checked.checked,{one},fake));
    fake=normal;fake.identity.pop_back();
    CHECK(!ex::verify_normal_form(*checked.checked,{one},fake));

    // Applying a dependent function and then taking snd specializes the
    // identity to fst of that exact application.
    const auto snd=ex::Projection::Second, fst=ex::Projection::First;
    auto projected=ex::normal_form_spine(*checked.checked,{one,snd});
    CHECK(ex::verify_normal_form_spine(*checked.checked,{one,snd},projected));
    CHECK(!ex::verify_normal_form_spine(*checked.checked,{one,fst},projected));
    CHECK(!ex::verify_normal_form_spine(*checked.checked,{z,snd},projected));
    auto second=dt::check_serialized(projected.value);
    auto link=dt::check_serialized(projected.identity);
    auto second_type=dt::id(nat,one,one);
    auto original=dt::Expr::make(dt::Kind::Second,{dt::app(term,one)});
    CHECK(second&&second.checked->term()==dt::refl(nat,one)&&second.checked->type()==second_type);
    CHECK(link&&link.checked->type()==dt::id(second_type,original,second.checked->term()));

    auto same_pair_type=dt::sigma(nat,nat);
    auto same_pair=dt::Expr::make(dt::Kind::Pair,{same_pair_type,z,z});
    auto pair=dt::Checker().check(same_pair,same_pair_type);
    CHECK(pair);
    auto left=ex::normal_form_spine(*pair.checked,{fst});
    CHECK(ex::verify_normal_form_spine(*pair.checked,{fst},left));
    CHECK(!ex::verify_normal_form_spine(*pair.checked,{snd},left));
    // Both artifacts check independently, but the value is still a redex.
    auto redex=dt::Expr::make(dt::Kind::First,{same_pair});
    auto reducible=ex::NormalForm{dt::serialize(redex,nat),dt::serialize(dt::refl(nat,z),dt::id(nat,redex,redex))};
    CHECK(dt::check_serialized(reducible.value)&&dt::check_serialized(reducible.identity));
    CHECK(!ex::verify_normal_form_spine(*pair.checked,{fst},reducible));
    CHECK(!ex::verify_normal_form_spine(*checked.checked,{fst},projected));
    CHECK(!ex::verify_normal_form_spine(*checked.checked,{dt::var(0),snd},projected));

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
    CHECK(!ex::verify_normal_form_spine(*cf.checked,{z},normal));
    CHECK(!ex::verify_normal_form(*checked.checked,{one},nf));

    // Project a function out of FHI1 data and apply it to a constructor
    // of the exact source signature.
    auto unit=ind::family(0);
    auto packed_type=dt::sigma(dt::pi(unit,unit),nat);
    auto packed_term=dt::Expr::make(dt::Kind::Pair,{packed_type,dt::lam(unit,dt::var(0)),z});
    auto packed=ind::Checker(sig).check(packed_term,packed_type);CHECK(packed);
    auto unpacked=ex::normal_form_spine(*packed.checked,{fst,ctor});
    CHECK(ex::verify_normal_form_spine(*packed.checked,{fst,ctor},unpacked));
    CHECK(!ex::verify_normal_form_spine(*packed.checked,{fst,z},unpacked));
    auto result=ind::check_serialized_for(sig,unpacked.value);
    CHECK(result&&result.checked->term()==ctor&&result.checked->type()==unit);
    CHECK(!ind::check_serialized_for(other,unpacked.identity));

    // The value artifact is tiny, while the certificate still contains the
    // unreduced argument. Verification must let replay spend unused steps
    // from the same budget rather than give each artifact an equal quota.
    auto constant=dt::Checker().check(dt::lam(nat,z),dt::pi(nat,nat));CHECK(constant);
    auto large=z;
    for(int i=0;i<40;++i)large=dt::succ(large);
    auto asymmetric=ex::normal_form(*constant.checked,{large});
    auto shared=p::Limits{};shared.steps=1000;
    CHECK(ex::verify_normal_form(*constant.checked,{large},asymmetric,shared));
    shared.steps=100;
    CHECK(!ex::verify_normal_form(*constant.checked,{large},asymmetric,shared));

    auto tiny=p::Limits{};tiny.steps=1;
    CHECK(!ex::verify_normal_form(*cf.checked,{z},nf,tiny));
    auto small=p::Limits{};small.nodes=1;
    CHECK(!ex::verify_normal_form_spine(*packed.checked,{fst,ctor},unpacked,small));
    bool exhausted=false;
    try{ex::normal_form_spine(*packed.checked,{fst,ctor},small);}
    catch(const p::Error& e){exhausted=e.status()==p::Status::ResourceLimit;}
    CHECK(exhausted);
    std::cout<<"dependent application and constructor normalization certificates passed\n";
}
