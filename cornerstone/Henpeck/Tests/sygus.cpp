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
    // Neither deterministic sampling nor finite reflection can find this
    // guarded model. It also exceeds the native unsigned 64-bit range.
    auto wide=s::parse_sygus(R"((set-logic BV)
      (synth-fun f ((a (_ BitVec 65))) (_ BitVec 65)
        ((E (_ BitVec 65) ((_ bv0 65) a))))
      (declare-var x (_ BitVec 65))
      (declare-var hp_input_0 Bool)
      (assume (= (bvadd x (_ bv1 65)) (_ bv18446744073709551659 65)))
      (constraint (= (f x) x)) (check-synth))");
    auto wide_result=s::cegis(p::Theory{},wide.query);
    CHECK(wide_result.proof&&wide_result.candidate&&
          s::verify(p::Theory{},wide.query,*wide_result.candidate,*wide_result.proof));
    const auto zero=p::Term::number(p::Integer(0),p::Type::bits(65));
    CHECK(wide_result.counterexamples.size()==1);
    const auto& witness=wide_result.counterexamples.front();
    CHECK(witness.at(wide.query.inputs.front())==p::Integer("18446744073709551658"));
    CHECK(s::verify_counterexample(p::Theory{},wide.query,zero,witness));
    CHECK(!s::verify_counterexample(p::Theory{},wide.query,*wide_result.candidate,witness));

    // Headstone's scalar disjunction fallback finds a model outside the
    // deterministic integer samples. The original HOL judgment still decides
    // whether that model is admissible for pruning.
    auto disjunction=s::parse_sygus(R"((set-logic LIA)
      (synth-fun f ((a Int)) Int ((E Int (0 a))))
      (declare-var x Int)
      (assume (or (= x 42) (= x 43)))
      (constraint (= (f x) x)) (check-synth))");
    auto scalar_result=s::cegis(p::Theory{},disjunction.query);
    CHECK(scalar_result.proof && scalar_result.candidate);
    CHECK(scalar_result.counterexamples.size()==1);
    CHECK(s::verify_counterexample(p::Theory{},disjunction.query,p::integer(0),
                                   scalar_result.counterexamples.front()));
    CHECK(s::verify(p::Theory{},disjunction.query,*scalar_result.candidate,*scalar_result.proof));
    auto xint=disjunction.query.inputs.front();
    p::Budget build_budget;
    s::CheckedGrammar scalar_grammar(disjunction.query,p::Theory{},build_budget);
    auto scalar_goal=scalar_grammar.goal(p::integer(0),build_budget);
    auto scalar_normal=s::normalized(p::Theory{},scalar_goal,build_budget);
    p::Budget scalar_budget;
    auto scalar_model=s::detail::headstone_scalar_model(scalar_normal,disjunction.query.inputs,scalar_budget);
    CHECK(scalar_model&&s::refutes(scalar_normal,*scalar_model,scalar_budget));
    p::Budget no_witness_budget;
    CHECK(!s::detail::headstone_scalar_model({scalar_normal.assumptions,p::Term::truth(true)},
                                              disjunction.query.inputs,no_witness_budget));
    auto nonscalar=p::Term::free("nat",p::Type::natural());
    CHECK(!s::detail::headstone_scalar_model(scalar_normal,{xint,nonscalar},scalar_budget));
    p::Limits scalar_tiny;scalar_tiny.steps=1;
    p::Budget scalar_tiny_budget(scalar_tiny);
    CHECK(!s::detail::headstone_scalar_model(scalar_normal,disjunction.query.inputs,scalar_tiny_budget));
    auto mixed_scalar=s::parse_sygus(R"((set-logic LIA)
      (synth-fun f ((a Int)) Int ((E Int (0 a))))
      (declare-var x Int) (declare-var b Bool)
      (assume (or (and b (= x 42)) (and (not b) (= x 43))))
      (constraint (= (f x) x)) (check-synth))");
    auto mixed_result=s::cegis(p::Theory{},mixed_scalar.query);
    CHECK(mixed_result.proof && mixed_result.counterexamples.size()==1);
    CHECK(s::verify_counterexample(p::Theory{},mixed_scalar.query,p::integer(0),
                                   mixed_result.counterexamples.front()));
    auto negative_scalar=s::parse_sygus(R"((set-logic LIA)
      (synth-fun f ((a Int)) Int ((E Int (0 a))))
      (declare-var x Int)
      (assume (or (= x (- 42)) (= x (- 43))))
      (constraint (= (f x) x)) (check-synth))");
    auto negative_result=s::cegis(p::Theory{},negative_scalar.query);
    CHECK(negative_result.proof && negative_result.counterexamples.size()==1);
    CHECK(s::verify_counterexample(p::Theory{},negative_scalar.query,p::integer(0),
                                   negative_result.counterexamples.front()));

    std::size_t overrides=0;
    auto overridden=s::cegis(p::Theory{},wide.query,{},s::default_verifier(),{}, {},
        [&](const auto&,const auto&,const auto&,auto)->std::optional<p::Values>{
            ++overrides;
            return {};
        });
    CHECK(overrides==2&&overridden.proof&&overridden.counterexamples.empty());
    auto no_proof=s::cegis(p::Theory{},wide.query,{},[](const auto&,const auto&,const auto&,auto){
        return std::optional<p::Certificate>{};
    });
    CHECK(no_proof.status==p::Status::Unknown&&!no_proof.candidate&&!no_proof.proof&&
          no_proof.counterexamples.size()==1);

    auto boolean=s::parse_sygus(R"(
      (synth-fun f () Bool ((B Bool (false true))))
      (declare-var x Bool)
      (assume x) (constraint f) (check-synth))");
    s::SearchLimits one_sample;
    one_sample.sample_assignments=1;
    p::Limits one_assignment;
    one_assignment.assignments=1;
    auto bool_result=s::cegis(p::Theory{},boolean.query,one_sample,s::default_verifier(),{},one_assignment);
    CHECK(bool_result.candidate==p::Term::truth(true)&&bool_result.proof&&bool_result.counterexamples.size()==1);
    CHECK(s::verify_counterexample(p::Theory{},boolean.query,p::Term::truth(false),
                                  bool_result.counterexamples.front()));
    auto tight=one_assignment;
    tight.bytes=3*sizeof(smtlib2::SExpr); // too small for the translated assumptions and negated conclusion
    auto fallback=s::cegis(p::Theory{},boolean.query,one_sample,s::default_verifier(),{},tight);
    CHECK(fallback.candidate==p::Term::truth(true)&&fallback.proof&&fallback.counterexamples.empty());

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
