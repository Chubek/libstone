#include "Algorithms/Synthesis/NativeSearch.hpp"
#include "NativeCall.hpp"
#include "Algorithms/Synthesis/Deepening.hpp"
#include "Algorithms/Synthesis/JointSygus.hpp"
#include "Algorithms/Synthesis/InductiveSearch.hpp"
#include "Algorithms/Synthesis/X86Backend.hpp"
#include <fstream>
#include <iostream>
#if defined(__x86_64__) && defined(__unix__)
#include <sys/mman.h>
#include <cstring>
#endif
namespace g=henpeck::algorithms::synthesis::general;
namespace is=henpeck::algorithms::synthesis::inductive;
namespace i=Henpeck::inductive;
namespace dt=Firestone::proof::dtt;
namespace p=Firestone::proof;
namespace x86=g::x86;
#define CHECK(x) do{if(!(x)){std::cerr<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)
int main(int argc,char** argv){
    auto joint=g::parse_joint_sygus(R"(
        (synth-fun f ((a Bool)) Bool ((B Bool (a false (not B)))))
        (synth-fun g ((b Bool)) Bool ((B Bool (b false (not B)))))
        (declare-var x Bool) (constraint (= (g (f x)) x)) (check-synth)
    )");
    g::Plan plan(p::Theory{},joint.domain,2);
    using O=g::CostOp;
    // Signed nonlinear, multi-objective cost with target-local features.
    g::CostProgram cost{{
        {{O::Nodes,p::Integer(0),0,p::Op::Free,""},{O::Nodes,p::Integer(0),1,p::Op::Free,""},
         {O::Mul,p::Integer(0),64,p::Op::Free,""},{O::Literal,p::Integer("100000000000000000000"),64,p::Op::Free,""},
         {O::Sub,p::Integer(0),64,p::Op::Free,""}},
        {{O::Depth,p::Integer(0),64,p::Op::Free,""}}
    }};
    auto restored=g::deserialize_cost(g::serialize_cost(cost));
    auto result=g::solve(plan,joint.problem,restored);
    if(!result.evidence.candidate)std::cerr<<result.diagnostic.message<<"\n";
    CHECK(result.evidence.candidate&&result.evidence.optimal);
    CHECK(g::replay_serialized(plan,joint.problem,restored,g::serialize_evidence(result.evidence)).status==p::Status::Checked);
    // User-supplied deterministic cost functions can return arbitrary ordered scores.
    const auto custom=[](const g::Candidate& candidate,p::Budget& budget){
        budget.tick();return p::Integer(-static_cast<std::int64_t>(candidate.at(0).depth()));
    };
    auto custom_result=g::solve(plan,joint.problem,custom);
    CHECK(custom_result.evidence.optimal&&g::replay(plan,joint.problem,custom,custom_result.evidence).status==p::Status::Checked);
    auto malformed=cost;malformed.objectives[0].clear();
    CHECK(g::solve(plan,joint.problem,malformed).diagnostic.status==p::Status::Error);
    g::Deepening<g::CostProgram> deep(p::Theory{},joint.domain,joint.problem,restored);
    auto tiny=p::Limits{};tiny.steps=1;
    CHECK(deep.advance(tiny).outcome.diagnostic.status==p::Status::ResourceLimit&&deep.next_height()==1);
    auto layer=deep.advance();
    CHECK(layer.height==1&&deep.next_height()==2);
    layer=deep.advance();
    CHECK(layer.height==2&&layer.outcome.evidence.candidate);
    auto schedule=g::compile_schedule(plan,restored);
    auto native=g::run_schedule(plan,joint.problem,schedule,restored);
    CHECK(native.evidence.optimal&&native.evidence.candidate);
    auto candidates=g::resolve_schedule(plan,schedule);
    auto row=std::find(candidates.begin(),candidates.end(),*native.evidence.candidate);
    CHECK(row!=candidates.end());
    g::Schedule partial{schedule[static_cast<std::size_t>(row-candidates.begin())]};
    auto partial_result=g::run_schedule(plan,joint.problem,partial,restored);
    CHECK(partial_result.evidence.candidate&&!partial_result.evidence.optimal&&!partial_result.evidence.infeasible);
    auto forged=schedule;forged.push_back(forged.front());
    CHECK(g::run_schedule(plan,joint.problem,forged,restored).diagnostic.status==p::Status::Error);
    forged=schedule;forged.front()[0]=9999;
    CHECK(g::run_schedule(plan,joint.problem,forged,restored).diagnostic.status==p::Status::Error);
    if(argc==2){std::ofstream f(argv[1]);f<<g::emit_native(plan,schedule,restored,"advanced");CHECK(f.good());}

    // Recursive list-length program is synthesized by enumerating methods of
    // the actual checked FHI1 eliminator. Every example is replayed via Id.
    auto sig=i::Signature::admit({{"List",0}},{{"nil",0,{},{}},{"cons",0,{i::Field::data(dt::nat()),i::Field::recursive(0)}, {}}});
    auto list=i::family(0),nat=dt::nat(),zero=dt::zero(),one=dt::succ(zero),two=dt::succ(one);
    auto step=dt::pi(nat,dt::pi(list,dt::pi(nat,nat)));
    auto id=dt::lam(nat,dt::lam(list,dt::lam(nat,dt::var(0))));
    auto inc=dt::lam(nat,dt::lam(list,dt::lam(nat,dt::succ(dt::var(0)))));
    auto fold=is::fold_rule(sig,0,list,{dt::lam(list,nat)},std::vector<std::string>{"Base","Step"});
    is::Grammar grammar{"Function",{
        {"Function",dt::pi(list,nat),{fold}},
        {"Base",nat,{{zero,{}},{one,{}}}},
        {"Step",step,{{id,{}},{inc,{}}}}
    }};
    is::Plan inductive(sig,grammar,2);
    auto nil=i::construct(0),cons=i::construct(1,{zero,nil}),cons2=i::construct(1,{one,cons});
    is::Plan data(sig,is::constructor_grammar(sig,0,{{"Nat",nat,{{zero,{}},{one,{}}}}}),3);
    CHECK(data.frontier().count(cons2.key())==1);
    is::Problem length{dt::pi(list,nat),{{{nil},nat,zero},{{cons},nat,one},{{cons2},nat,two}}};
    auto synthesized=is::solve(inductive,length);
    if(!synthesized.evidence)std::cerr<<synthesized.diagnostic.message<<"\n";
    CHECK(synthesized.evidence&&is::replay(inductive,length,*synthesized.evidence).status==p::Status::Checked);
    auto checked_function=i::check_serialized_for(sig,synthesized.evidence->candidate);
    CHECK(checked_function);
    auto theorem=dt::id(nat,dt::app(checked_function.checked->term(),cons2),two);
    is::Plan proof_plan(sig,{"Proof",{{"Proof",theorem,{{dt::refl(nat,two),{}}}}}},1);
    auto proof_answer=is::solve(proof_plan,{theorem,{}});
    CHECK(proof_answer.evidence&&is::replay(proof_plan,{theorem,{}},*proof_answer.evidence).status==p::Status::Checked);
    auto changed=length;changed.examples[2].expected=one;
    CHECK(is::replay(inductive,changed,*synthesized.evidence).status==p::Status::Error);
    auto truncated=*synthesized.evidence;truncated.candidate.pop_back();
    CHECK(is::replay(inductive,length,truncated).status==p::Status::Error);
    // A genuinely indexed ADT grammar carries its length in the target type.
    auto vec=i::Signature::admit({{"Vec",1}},{{"nil",0,{}, {zero}},
        {"cons",0,{i::Field::data(nat),i::Field::data(nat),i::Field::recursive(0,{dt::var(1)})},{dt::succ(dt::var(2))}}});
    auto cons_rule=dt::lam(i::family(0,{zero}),i::construct(1,{zero,one,dt::var(0)}));
    is::Plan indexed(vec,{"One",{{"Empty",i::family(0,{zero}),{{i::construct(0),{}}}},
        {"One",i::family(0,{one}),{{cons_rule,{"Empty"}}}}}},2);
    auto v=is::solve(indexed,{i::family(0,{one}),{}});
    CHECK(v.evidence);
    CHECK(is::replay(indexed,{i::family(0,{two}),{}},*v.evidence).status==p::Status::Error);

    // Check an actual x86-64 register-only function including arithmetic,
    // a full-width literal, bitwise operations and an immediate shift.
    auto word=x86::word();auto a=p::Term::free("a",word),b=p::Term::free("b",word);
    auto literal=p::Term::number(p::Integer("18446744073709551615"),word);
    auto shift=p::binary(p::Op::BvShl,a,p::Term::number(p::Integer(3),word));
    auto body=p::binary(p::Op::BvXor,p::binary(p::Op::Mul,shift,b),p::unary(p::Op::BvNot,literal));
    auto artifact=x86::compile(p::Theory{},body,{a,b});
    p::Budget backend_budget;
    CHECK(!x86::encodable(p::Theory{},p::binary(p::Op::BvShl,a,b),{a,b},backend_budget));
    CHECK(x86::encodable(p::Theory{},body,{a,b},backend_budget));
    CHECK(x86::verify_bytes(p::Theory{},body,{a,b},artifact).status==p::Status::Checked);
    auto round=x86::deserialize(x86::serialize(artifact));
    CHECK(x86::verify_bytes(p::Theory{},body,{a,b},round).status==p::Status::Checked);
    // Exercise every supported ALU opcode and ABI argument register.
    for(const auto op:{p::Op::Add,p::Op::Sub,p::Op::Mul,p::Op::BvAnd,p::Op::BvOr,p::Op::BvXor}){
        auto term=p::binary(op,a,b);
        auto m=x86::compile(p::Theory{},term,{a,b});
        CHECK(x86::verify_bytes(p::Theory{},term,{a,b},m).status==p::Status::Checked);
    }
    for(const auto op:{p::Op::Neg,p::Op::BvNot}){
        auto term=p::unary(op,a);
        auto m=x86::compile(p::Theory{},term,{a});
        CHECK(x86::verify_bytes(p::Theory{},term,{a},m).status==p::Status::Checked);
    }
    auto shr=p::binary(p::Op::BvLShr,a,p::Term::number(p::Integer(63),word));
    CHECK(x86::verify_bytes(p::Theory{},shr,{a},x86::compile(p::Theory{},shr,{a})).status==p::Status::Checked);
    std::vector<p::Term> six{a,b};
    for(unsigned j=0;j<4;++j)six.push_back(p::Term::free("arg"+std::to_string(j),word));
    for(const auto& term:six)
        CHECK(x86::verify_bytes(p::Theory{},term,six,x86::compile(p::Theory{},term,six)).status==p::Status::Checked);
    // Connect actual machine bytes to a proof-producing synthesis result.
    auto bv=g::parse_joint_sygus(R"(
        (synth-fun f ((a (_ BitVec 64))) (_ BitVec 64) ((B (_ BitVec 64) (a))))
        (declare-var x (_ BitVec 64)) (constraint (= (f x) x)) (check-synth)
    )");
    g::Plan bv_plan(p::Theory{},bv.domain,1);
    auto bv_answer=g::solve(bv_plan,bv.problem);
    CHECK(bv_answer.evidence.candidate&&bv_answer.evidence.proof);
    auto compiled=x86::compile(bv_plan.theory(),bv_answer.evidence.candidate->front(),bv_plan.domain().targets.front().formals);
    CHECK(x86::verify_synthesized(bv_plan,bv.problem,*bv_answer.evidence.candidate,*bv_answer.evidence.proof,{compiled}));
    auto invalid=artifact;invalid.code.push_back(0xc3);
    CHECK(x86::verify_bytes(p::Theory{},body,{a,b},invalid).status==p::Status::Error);
    invalid=artifact;invalid.code={0x48,0x89,0x07,0xc3}; // memory store
    CHECK(x86::verify_bytes(p::Theory{},body,{a,b},invalid).status==p::Status::Error);
    invalid=artifact;invalid.code={0x48,0x89,0xf0,0xc3}; // return second, mismatched claim
    CHECK(x86::verify_bytes(p::Theory{},body,{a,b},invalid).status==p::Status::Error);
#if defined(__x86_64__) && defined(__unix__)
    void* memory=mmap(nullptr,artifact.code.size(),PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);
    CHECK(memory!=MAP_FAILED);
    std::memcpy(memory,artifact.code.data(),artifact.code.size());
    CHECK(mprotect(memory,artifact.code.size(),PROT_READ|PROT_EXEC)==0);
    using Function=std::uint64_t(*)(std::uint64_t,std::uint64_t);
    auto fn=reinterpret_cast<Function>(memory);
    for(auto x:{std::uint64_t(0),std::uint64_t(1),std::uint64_t(0xffffffffffffffffULL),std::uint64_t(0x123456789abcdef0ULL)})
        for(auto y:{std::uint64_t(0),std::uint64_t(19),std::uint64_t(0xffffffffffffffffULL)}){
            CHECK(Henpeck::tests::call_word_code(fn,x,y)==(x<<3)*y);
        }
    CHECK(munmap(memory,artifact.code.size())==0);
#endif
    std::cout<<"advanced cost, generated native schedule, recursive FHI synthesis and x86 translation validation passed\n";
}
