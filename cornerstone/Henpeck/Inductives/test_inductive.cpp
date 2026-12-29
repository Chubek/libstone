#include "Inductive.hpp"
#include "../Extraction/Extract.hpp"
#include <iostream>

using namespace Henpeck::inductive;
namespace ex=Henpeck::extraction;
static int checks=0;
static void test(bool b,const char* why){++checks;if(!b)throw std::runtime_error(why);}
template<typename Fn> static void rejects(Fn f,const char* why){
    bool bad=false;try{f();}catch(const Error&){bad=true;}test(bad,why);
}
static void checked(const Result& r,const char* why){
    if(!r)throw std::runtime_error(std::string(why)+": "+r.diagnostic.message);
    ++checks;
}
static void vectors(){
    auto s=Signature::admit({{"VecNat",1}},
      {{"nil",0,{}, {dt::zero()}},
       {"cons",0,{Field::data(nat()),Field::data(nat()),Field::recursive(0,{var(1)})},{dt::succ(var(2))}}});
    Checker k(s);
    auto one=dt::succ(dt::zero()),two=dt::succ(one);
    auto nil=construct(0),v1=construct(1,{dt::zero(),one,nil}),v2=construct(1,{one,two,v1});
    auto good=k.check(v2,family(0,{two}));checked(good,"indexed constructor");
    test(!k.check(v2,family(0,{one})),"wrong vector length");
    test(!k.check(construct(1,{one,one,nil}),family(0,{two})),"wrong recursive index");
    auto P=dt::lam(nat(),dt::lam(family(0,{var(0)}),nat()));
    auto step=dt::lam(nat(),dt::lam(nat(),dt::lam(family(0,{var(1)}),dt::lam(nat(),dt::succ(var(0))))));
    auto len=eliminate(0,{P},{dt::zero(),step},v2);
    auto result=k.check(len,nat());checked(result,"vector length recursor");
    Budget b;
    test(normalize(s,len,b)==two,"vector length iota");
    auto proof=k.check(dt::refl(nat(),two),dt::id(nat(),len,two));checked(proof,"computed length proof");
    auto wire=serialize(*proof.checked);
    checked(check_serialized(wire),"inductive certificate replay");
    checked(check_serialized_for(s,wire),"pinned certificate replay");
    auto other=Signature::admit({{"Unit",0}},{{"unit",0,{},{}}});
    test(!check_serialized_for(other,wire),"wrong expected signature");
    auto signature_only=std::string("FHI1;");
    field(signature_only,s.key());
    auto mismatch=check_serialized_for(other,signature_only);
    test(!mismatch&&mismatch.diagnostic.message=="inductive signature identity mismatch",
         "pinned replay should reject the signature before decoding the term");
    test(!check_serialized_for(s,signature_only),"matching signature with missing term");
    test(!check_serialized(wire+"x"),"trailing artifact");
    test(!dt::check_serialized(wire),"cross foundation FSD1 rejection");
    test(!dt::Checker().check(v2,family(0,{two})),"legacy checker extension rejection");
    test(!k.check(eliminate(0,{P},{dt::zero(),dt::zero()},v2),nat()),"ill typed method rejection");
    test(!k.check(eliminate(0,{P},{step},v2),nat()),"missing method");
    test(!k.check(construct(88),nat()),"unknown constructor");
    auto motive=dt::lam(nat(),dt::lam(family(0,{var(0)}),dt::id(nat(),var(1),var(1))));
    auto ih=dt::id(nat(),var(2),var(2));
    auto meth=dt::lam(nat(),dt::lam(nat(),dt::lam(family(0,{var(1)}),
        dt::lam(ih,dt::refl(nat(),dt::succ(var(3)))))));
    auto dependent=eliminate(0,{motive},{dt::refl(nat(),dt::zero()),meth},v2);
    checked(k.check(dependent,dt::id(nat(),two,two)),"dependent induction");
    auto sig=dt::sigma(nat(),dt::id(nat(),var(0),two));
    auto pair=Expr::make(Kind::Pair,{sig,len,dt::refl(nat(),two)});
    auto witness=k.check(pair,sig);checked(witness,"constructive witness");
    auto w=ex::natural_witness(*witness.checked);
    test(w.value==2&&ex::verify(w),"witness replay");w.value=1;test(!ex::verify(w),"forged witness");
    Limits tiny;tiny.steps=1;test(!k.check(v2,family(0,{two}),tiny),"budget");
}
static void mutual_types(){
    auto s=Signature::admit({{"Even",1},{"Odd",1}},{
        {"Even0",0,{}, {dt::zero()}},
        {"EvenS",0,{Field::data(nat()),Field::recursive(1,{var(0)})},{dt::succ(var(1))}},
        {"OddS",1,{Field::data(nat()),Field::recursive(0,{var(0)})},{dt::succ(var(1))}}
    });
    Checker k(s);
    auto z=dt::zero(),one=dt::succ(z),two=dt::succ(one);
    auto e0=construct(0),o1=construct(2,{z,e0}),e2=construct(1,{one,o1});
    checked(k.check(e2,family(0,{two})),"mutual constructors");
    auto pe=dt::lam(nat(),dt::lam(family(0,{var(0)}),nat()));
    auto po=dt::lam(nat(),dt::lam(family(1,{var(0)}),nat()));
    auto ms_e=dt::lam(nat(),dt::lam(family(1,{var(0)}),dt::lam(nat(),dt::succ(var(0)))));
    auto ms_o=dt::lam(nat(),dt::lam(family(0,{var(0)}),dt::lam(nat(),dt::succ(var(0)))));
    auto count=eliminate(0,{pe,po},{z,ms_e,ms_o},e2);
    checked(k.check(count,nat()),"mutual eliminator");
    Budget b;test(normalize(s,count,b)==two,"mutual recursion normal form");
    test(!k.check(eliminate(1,{pe,po},{z,ms_e,ms_o},e2),nat()),"wrong mutual scrutinee");
    auto empty=Signature::admit({{"Empty",0}},{});
    auto absurd=dt::lam(family(0),eliminate(0,{dt::lam(family(0),nat())},{},var(0)));
    checked(Checker(empty).check(absurd,dt::pi(family(0),nat())),"empty inductive elimination");
}
static void tree_and_scope(){
    // Two recursive hypotheses and an open motive that captures an outer Nat.
    auto s=Signature::admit({{"Tree",0}},{{"leaf",0,{Field::data(nat())},{}},
       {"node",0,{Field::recursive(0),Field::recursive(0)},{}}});
    Checker k(s);
    auto leaf=construct(0,{dt::zero()}),node=construct(1,{leaf,leaf});
    auto P=dt::lam(family(0),nat());
    auto leaf_method=dt::lam(nat(),dt::succ(dt::zero()));
    auto sum_motive=dt::lam(nat(),nat());
    auto sum_step=dt::lam(nat(),dt::lam(nat(),dt::succ(var(0))));
    // node fields left/right and induction results l/r; l+r
    auto sum=Expr::make(Kind::NatRec,{sum_motive,var(1),sum_step,var(0)});
    auto node_method=dt::lam(family(0),dt::lam(family(0),dt::lam(nat(),dt::lam(nat(),sum))));
    auto leaves=eliminate(0,{P},{leaf_method,node_method},node);
    checked(k.check(leaves,nat()),"tree with two recursive hypotheses");
    Budget b;test(normalize(s,leaves,b)==dt::succ(dt::succ(dt::zero())),"tree leaves count");
    // Open proof motive says every tree agrees with an external Nat.
    auto Q=dt::lam(family(0),dt::id(nat(),var(1),var(1)));
    auto lproof=dt::lam(nat(),dt::refl(nat(),var(1)));
    auto nproof=dt::lam(family(0),dt::lam(family(0),
       dt::lam(dt::id(nat(),var(2),var(2)),dt::lam(dt::id(nat(),var(3),var(3)),dt::refl(nat(),var(4))))));
    auto scoped=dt::lam(nat(),eliminate(0,{Q},{lproof,nproof},node));
    checked(k.check(scoped,dt::pi(nat(),dt::id(nat(),var(0),var(0)))),"outer motive scope");
}
static void safety(){
    rejects([]{Signature::admit({{"T",0}},{{"T",0,{},{}}});},"duplicate declaration");
    rejects([]{Signature::admit({{"T",0}},{{"Bad",0,{Field::data(dt::pi(family(0),nat()))},{}}});},"negative occurrence");
    rejects([]{Signature::admit({{"T",0}},{{"Bad",0,{Field::recursive(2)},{}}});},"unknown recursive family");
    rejects([]{Signature::admit({{"T",1}},{{"Bad",0,{Field::recursive(0,{var(0)})},{dt::zero()}}});},"escaping index");
    rejects([]{Signature::admit({{"T",1}},{{"Bad",0,{Field::data(dt::pi(nat(),nat()))},{var(0)}}});},"non-Nat index");
    rejects([]{Signature::admit({{"T",0}},{{"Bad",0,{Field::data(universe(0))},{}}});},"universe level rejection");
    auto f=dt::lam(nat(),dt::succ(var(0)));
    auto cf=dt::Checker().check(f,dt::pi(nat(),nat()));
    test(bool(cf),"constructive source function");
    for(std::uint64_t i=0;i<24;++i){
        auto x=ex::compute(*cf.checked,i);
        test(x.value==i+1&&ex::verify(*cf.checked,i,x),"extracted function equality");
    }
    auto s=Signature::admit({{"U",0}},{{"unit",0,{},{}}});
    auto cf2=Checker(s).check(f,dt::pi(nat(),nat()));checked(cf2,"inductive constructive function");
    auto x=ex::compute(*cf2.checked,8);test(x.value==9&&ex::verify(*cf2.checked,8,x),"FHI computation");
    test(!ex::verify(*cf2.checked,7,x),"wrong computation input");
    ++x.value;test(!ex::verify(*cf2.checked,8,x),"wrong computation value");
    auto wire=serialize(*cf2.checked);
    for(std::size_t i=0;i<wire.size();++i)
        test(!check_serialized(std::string_view(wire).substr(0,i)),"truncated FHI certificate");
}
int main(){
    try{vectors();mutual_types();tree_and_scope();safety();std::cout<<checks<<" inductive and constructive checks passed\n";}
    catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
