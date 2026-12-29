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
    auto applications=s::parse_sygus(R"(
      (synth-fun difference ((a Int) (b Int)) Int
        ((E Int) (A Int)) ((E Int ((- A A))) (A Int (a b))))
      (declare-var a Int) (declare-var b Int)
      (constraint (= (difference (+ a 1) b) (- (+ a 1) b)))
      (constraint (= (difference b a) (- b a)))
      (constraint (= (difference a a) (- a a)))
      (constraint (= (difference (difference a b) a) (- (- a b) a)))
      (check-synth)
    )");
    CHECK(applications.query.function);
    const auto& fn=*applications.query.function;
    CHECK(fn.applications.size()==5);
    auto multi=s::cegis(p::Theory{},applications.query);
    CHECK(multi.candidate&&*multi.candidate==p::binary(p::Op::Sub,fn.parameters[0],fn.parameters[1]));
    CHECK(multi.proof&&s::verify(p::Theory{},applications.query,*multi.candidate,*multi.proof));
    const auto decoded=p::deserialize(p::serialize(*multi.proof));
    CHECK(s::verify(p::Theory{},applications.query,*multi.candidate,decoded));
    auto changed=applications.query;
    changed.function->applications[0].arguments[0]=p::integer(9);
    CHECK(!s::verify(p::Theory{},changed,*multi.candidate,decoded));
    changed.function->applications[0].arguments[0]=changed.result;
    CHECK(s::cegis(p::Theory{},changed).status==p::Status::Error);
    for(const auto& bad:{
        "(synth-fun f ((a Bool)) Bool ((B Bool (a)))) (constraint (f 0)) (check-synth)",
        "(synth-fun f ((a Bool)) Bool ((B Bool (a)))) (constraint (f)) (check-synth)",
        "(synth-fun f ((a Bool)) Bool ((B Bool (a)))) (constraint (f x)) (check-synth)",
        "(synth-fun f () Bool ((B Bool (true)))) (declare-var $sygus_call.1 Bool) (constraint f) (check-synth)",
        "(synth-fun f () Bool ((B Bool (true)))) (assume f) (constraint f) (check-synth)",
        "(synth-fun f () Bool ((B Int)) ((B Bool (true)))) (constraint f) (check-synth)",
        "(synth-fun f () Bool ((B Bool (true)))) (constraint f) (check-synth) (check-synth)",
        "(synth-fun f () Bool ((B Bool (true)))) (constraint f)",
        "(synth-fun f () Bool ((B Bool (true)))) (constraint (= f 1)) (check-synth)"}) {
        bool rejected=false;try{s::parse_sygus(bad);}catch(const p::Error&){rejected=true;}CHECK(rejected);
    }
    auto small=p::Limits{};small.steps=20;
    bool limited=false;
    try{s::parse_sygus(source,small);}catch(const p::Error& e){limited=e.status()==p::Status::ResourceLimit;}
    CHECK(limited);
    std::cout<<"SyGuS command frontend and checked synthesis passed\n";
}
