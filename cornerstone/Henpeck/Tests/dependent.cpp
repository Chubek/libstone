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
    std::cout<<"dependent frontend: FSD1/FHI1, extraction and rejection passed\n";
}
