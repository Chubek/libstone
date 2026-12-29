#include "Algorithms/Synthesis/Sygus.hpp"
#include <iostream>
namespace s=henpeck::algorithms::synthesis;
namespace p=Firestone::proof;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(){
    auto source=R"(
      (set-logic LIA)
      (synth-fun sum ((a Int) (b Int)) Int
        ((E Int)) ((E Int (0 a b (+ E E)))))
      (declare-var x Int) (declare-var y Int)
      (constraint (= (sum x y) (+ x y)))
      (check-synth)
    )";
    auto task=s::parse_sygus(source);
    auto r=s::cegis(p::Theory{},task.query);
    if(!r.proof)std::cerr<<r.diagnostic<<"\n";
    CHECK(r.candidate&&r.proof&&s::verify(p::Theory{},task.query,*r.candidate,*r.proof));
    auto bv=s::parse_sygus(R"((set-logic BV)
      (synth-fun invert ((a (_ BitVec 2))) (_ BitVec 2) ((I (_ BitVec 2) (#b00 a (bvnot I)))))
      (declare-var x (_ BitVec 2))
      (constraint (= (invert x) (bvnot x))) (check-synth))");
    auto rr=s::cegis(p::Theory{},bv.query);
    CHECK(rr.proof&&s::verify(p::Theory{},bv.query,*rr.candidate,*rr.proof));
    auto constant=s::parse_sygus("(synth-fun f () Bool ((B Bool (true false)))) (constraint f) (check-synth)");
    CHECK(s::cegis(p::Theory{},constant.query).proof);
    for(const auto& bad:{
        "(synth-fun f ((a Bool)) Bool ((B Bool (a)))) (declare-var x Bool) (declare-var y Bool) (constraint (and (f x) (f y))) (check-synth)",
        "(synth-fun f () Bool ((B Int)) ((B Bool (true)))) (constraint f) (check-synth)",
        "(synth-fun f () Bool ((B Bool (true)))) (constraint f) (check-synth) (check-synth)",
        "(synth-fun f () Bool ((B Bool (true)))) (constraint f)",
        "(synth-fun f () Bool ((B Bool (true)))) (constraint (= f 1)) (check-synth)"}) {
        bool rejected=false;try{s::parse_sygus(bad);}catch(const p::Error&){rejected=true;}CHECK(rejected);
    }
    std::cout<<"SyGuS command frontend and checked synthesis passed\n";
}
