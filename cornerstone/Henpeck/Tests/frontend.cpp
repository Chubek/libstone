#include "Frontend/Frontend.hpp"
#include <iostream>
#define CHECK(x) do { if(!(x)) { std::cerr << "failed " << #x << '\n'; return 1; } } while(false)
int main(){
    using namespace henpeck;
    Workspace w;
    w.load(R"(
theory Logic : HOL {
    theorem identity : forall P:Bool, P -> P
    proof { intro P; intro h; exact h; }
    theorem compose : forall P:Bool, forall Q:Bool, forall R:Bool, (P -> Q) -> (Q -> R) -> P -> R
    proof { intro P; intro Q; intro R; intro pq; intro qr; intro p; apply qr; apply pq; exact p; }
    theorem pair : true && true proof { split; auto; auto; }
    theorem ex : exists x:Nat, x = 1 proof { witness 1; reflexivity; }
    theorem shadow : forall x:Bool, forall x:Bool, x -> x proof { auto; }
    theorem one : forall P:Bool, P -> P proof { exact identity; }
    def twice(n:Nat):Nat = n+n;
    def always(n:Nat):Nat = 0;
    theorem expand : forall n:Nat, twice(n)=n+n proof { auto; }
    theorem constdef : always(3)=0 proof { auto; }
    theorem arith : forall x:Int, x<=3 -> x<=4 proof { intro x; intro h; linarith; }
    theorem bv : forall x:BV8, x*2=shl(x,1) proof { intro x; bv_decide; }
})");
    CHECK(w.session().proofs().size()==10);
    auto old=w.session().revision();
    bool rejected=false;
    try{w.load("theory Bad : HOL { sort Abandoned; theorem no : false proof { auto; } }");}
    catch(const std::exception&){rejected=true;}
    CHECK(rejected && w.session().revision()==old && !w.session().theory().sorts().count("Abandoned"));
    w.load("theory Other : HOL { import Logic; sort New; theorem reuse : forall P:Bool, P -> P proof { exact identity; } }");
    CHECK(w.session().proofs().size()==11);
    for(const auto& sample : {"theory Bad : HOL { theorem no : true proof { auto; auto; } }","theory Bad : HOL { theorem no : true + 1 proof { auto; } }","theory Bad : HOL { import Missing; }","theory Bad : DTT { }","theory Bad : HOL {} tail","theory Bad : HOL { axiom A : false; theorem no : false proof { axiom A; } }"}){
        rejected=false;try{w.load(sample);}catch(const std::exception&){rejected=true;}CHECK(rejected);
    }
    Workspace intuitionistic{Session(lp::Logic::IntuitionisticHOL)};
    intuitionistic.load("theory Constructive : IHOL { theorem id : forall x:Bool, x -> x proof { auto; } }");
    rejected=false;try{intuitionistic.load("theory Classical : IHOL { theorem em : forall x:Bool, x || !x proof { intro x; auto; } }");}catch(const std::exception&){rejected=true;}CHECK(rejected);
    std::cout<<"frontend: checked declarations, scripts, rollback, diagnostics and foundations passed\n";
}
