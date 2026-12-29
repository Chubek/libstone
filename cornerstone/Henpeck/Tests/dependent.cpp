#include "Frontend/Dependent.hpp"
#include "Extraction/Extract.hpp"
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr << "failed " << #x << '\n'; return 1; } } while(false)
int main(){
    using namespace henpeck;
    auto d=DependentParser("theory Test : DTT { theorem w : sigma(n:Nat,Id(Nat,n,2)) = pair(sigma(n:Nat,Id(Nat,n,2)),2,refl(Nat,2)); }").parse();
    auto r=dt::check_serialized(d.artifacts.at("w"));CHECK(r);
    CHECK(Henpeck::extraction::natural_witness(*r.checked).value==2);
    auto v=DependentParser("theory Vec : DTT { family V(1); constructor Nil():V(0); constructor Cons(n:Nat,h:Nat,t:V(n)):V(succ(n)); theorem one:V(1)=Cons(0,5,Nil()); }").parse();
    CHECK(ind::check_serialized(v.artifacts.at("one")));
    CHECK(!dt::check_serialized(v.artifacts.at("one")));
    for(const auto& bad : {"theory Bad:DTT { theorem t:Nat=refl(Nat,0); }","theory Bad:DTT { family V(1); constructor N():V(0); theorem t:V(1)=N(); }","theory Bad:DTT { family V(0); constructor Bad(f:pi(x:V(),Nat)):V(); }","theory Bad:DTT { theorem t:Type0=Type0; }"}){
        bool failed=false;try{DependentParser(bad).parse();}catch(const std::exception&){failed=true;}CHECK(failed);
    }
    const std::string families="theory V:DTT { family Vec(1); constructor Nil():Vec(0); constructor Cons(n:Nat,h:Nat,t:Vec(n)):Vec(succ(n)); theorem one:Vec(1)=Cons(0,5,Nil()); ";
    const std::string motive="motives(Vec:lam(n:Nat,lam(v:Vec(n),Nat)))";
    const std::string method="Cons:lam(n:Nat,lam(h:Nat,lam(t:Vec(n),lam(ih:Nat,succ(ih)))))";
    auto named=DependentParser(families+"theorem len:Nat=cases(Vec,one,"+motive+",branches("+method+",Nil:0)); theorem eq:Id(Nat,len,1)=refl(Nat,1); }").parse();
    CHECK(ind::check_serialized(named.artifacts.at("eq")));
    for(const auto& branches:{std::string("Nil:0"),std::string("Nil:0,Nil:0,")+method,std::string("Nil:0,Unknown:0"),std::string("Nil:0,Cons:0")}){
        bool failed=false;try{DependentParser(families+"theorem len:Nat=cases(Vec,one,"+motive+",branches("+branches+")); }").parse();}
        catch(const std::exception&){failed=true;}CHECK(failed);
    }

    // The branch body's target depends on the constructor's result index.
    const std::string proof="theorem eq:Id(Nat,1,1)=cases(Vec,one,motives(Vec(n,v)=>Id(Nat,n,n)),";
    const std::string cons="Cons(n,h,t,ih)=>refl(Nat,succ(n))",nil="Nil()=>refl(Nat,0)";
    auto short_cases=DependentParser(families+proof+"branches("+cons+","+nil+")); }").parse();
    auto reordered=DependentParser(families+proof+"branches("+nil+","+cons+")); }").parse();
    CHECK(ind::check_serialized(short_cases.artifacts.at("eq")));
    CHECK(short_cases.artifacts==reordered.artifacts);

    // A cross-family induction hypothesis has the other motive's type,
    // which here captures a variable from outside the eliminator.
    auto mutual=DependentParser(R"(
      theory Mutual:DTT {
        family Even(1); family Odd(1);
        constructor EZero():Even(0);
        constructor EStep(n:Nat,o:Odd(n)):Even(succ(n));
        constructor OStep(n:Nat,e:Even(n)):Odd(succ(n));
        theorem count:pi(x:Nat,Nat)=lam(x:Nat,
          cases(Even,EStep(1,OStep(0,EZero())),
            motives(Odd(n,v)=>Id(Nat,x,x),Even(n,v)=>Nat),
            branches(OStep(n,e,ih)=>refl(Nat,x),
                     EStep(n,o,ih)=>fst(pair(sigma(a:Nat,Id(Nat,x,x)),x,ih)),
                     EZero: x)));
        theorem eq:Id(Nat,app(count,3),3)=refl(Nat,3);
      }
    )").parse();
    CHECK(ind::check_serialized(mutual.artifacts.at("eq")));

    auto tree=DependentParser(R"(
      theory T:DTT {
        family Tree(0); family Empty(0);
        constructor Leaf(n:Nat):Tree();
        constructor Node(l:Tree(),r:Tree()):Tree();
        theorem left:Nat=cases(Tree,Node(Leaf(7),Leaf(9)),
          motives(Empty(v)=>Nat,Tree(v)=>Nat),
          branches(Node(l,r,lh,rh)=>lh,Leaf(n)=>n));
        theorem eq:Id(Nat,left,7)=refl(Nat,7);
        theorem empty:pi(v:Empty(),Nat)=lam(v:Empty(),cases(Empty,v,
          motives(Tree(t)=>Nat,Empty(t)=>Nat),
          branches(Leaf(n)=>n,Node(l,r,lh,rh)=>rh)));
      }
    )").parse();
    CHECK(ind::check_serialized(tree.artifacts.at("eq")));
    CHECK(ind::check_serialized(tree.artifacts.at("empty")));
    auto no_constructors=DependentParser(R"(
      theory T:DTT {
        family Empty(0);
        theorem absurd:pi(v:Empty(),Nat)=lam(v:Empty(),
          cases(Empty,v,motives(Empty(t)=>Nat),branches()));
      }
    )").parse();
    CHECK(ind::check_serialized(no_constructors.artifacts.at("absurd")));

    for(const auto* bad:{
            "motives(),branches(Nil()=>0,Cons(n,h,t,ih)=>0)",
            "motives(Vec(v)=>Nat),branches(Nil()=>0,Cons(n,h,t,ih)=>0)",
            "motives(Vec(n,v)=>Nat,Vec(n,v)=>Nat),branches(Nil()=>0,Cons(n,h,t,ih)=>0)",
            "motives(Vec(n,v)=>Nat),branches(Nil()=>0,Cons(n,h,t)=>0)",
            "motives(Vec(n,v)=>Nat),branches(Nil(n)=>0,Cons(n,h,t,ih)=>0)",
            "motives(Vec(n,v)=>Nat),branches(Nil()=>0,Cons(n,n,t,ih)=>0)",
            "motives(Vec(n,v)=>Nat),branches(Nil()=>0,Cons(Nat,h,t,ih)=>0)",
            "motives(Vec(n,v)=>Nat),branches(Nil()=>0,Cons(n,h,t,ih)=>v)",
            "motives(Vec(n,v)=>Nat),branches(Nil()=>0,Cons(n,h,t,ih)=>t)"}){
        bool rejected=false;
        try{DependentParser(families+"theorem bad:Nat=cases(Vec,one,"+bad+"); }").parse();}
        catch(const SourceError& e){rejected=e.status()==lp::Status::Error;}
        CHECK(rejected);
    }

    auto limited=lp::Limits{};
    limited.depth=6;
    bool exhausted=false;
    try{DependentParser(families+proof+"branches("+cons+","+nil+")); }",limited).parse();}
    catch(const SourceError& e){exhausted=e.status()==lp::Status::ResourceLimit;}
    CHECK(exhausted);
    std::cout<<"dependent frontend: FSD1/FHI1, extraction and rejection passed\n";
}
