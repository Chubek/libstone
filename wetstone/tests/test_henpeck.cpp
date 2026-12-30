#include "proof/HenpeckSolver.hpp"
#include "symbolic-exec/HeapExec.hpp"
#if __has_include(<gmpxx.h>) && defined(WETSTONE_TEST_POLY_PROOF)
#include "proof/PolyhedralProof.hpp"
#endif
#include "../../cornerstone/Henpeck/Core/Session.hpp"
#include <cassert>
#include <iostream>
using namespace wetstone;
int main(){
    namespace h=proof::henpeck;namespace p=Firestone::proof;
    using symbolic::Expr;using symbolic::Kind;
    auto x=Expr::variable("x");auto y=Expr::variable("y");
    h::Obligation obligation{{Expr::binary(Kind::Le,x,y),Expr::binary(Kind::Le,y,Expr::integer(7))},Expr::binary(Kind::Le,x,Expr::integer(7))};
    auto artifact=h::certify(obligation);assert(artifact&&h::replay(obligation,*artifact));
    henpeck::Session session;
    auto claim=h::Translator({}).judgment(obligation);
    session.admit("wetstone_bound",claim,p::deserialize(artifact->certificate));
    assert(session.proofs().contains("wetstone_bound"));
    auto other=obligation;other.conclusion=Expr::binary(Kind::Le,x,Expr::integer(6));
    assert(!h::replay(other,*artifact));
    auto bad=*artifact;bad.certificate+="!";assert(!h::replay(obligation,bad));
    auto unsupported=obligation;unsupported.conclusion=Expr::binary(Kind::Eq,Expr::binary(Kind::Div,x,y),x);
    assert(!h::certify(unsupported));
    h::Solver solver;
    auto condition=Expr::binary(Kind::Eq,x,Expr::integer(42));
    assert(solver.check({condition}).status==symbolic::CheckResult::Sat&&solver.last_model().at("x")==42);
    auto impossible=symbolic::PathCondition{Expr::binary(Kind::Lt,x,Expr::integer(0)),Expr::binary(Kind::Ge,x,Expr::integer(0))};
    assert(solver.check(impossible).status==symbolic::CheckResult::Unsat&&solver.last_certificate());
    assert(h::replay({impossible,Expr::boolean(false)},*solver.last_certificate()));
    // Independent checked solver discharges out-of-bounds paths in the
    // symbolic memory executor without assuming any concrete input.
    namespace M=symbolic::memory;using ir::Opcode;using A=ir::Operand;
    ir::Function load{"bounded_load",0,{0},{{0,{{Opcode::AddressOf,1,{},{},{},"g"},
        {Opcode::Load,2,{A::ref(1),A::ref(0)}},{Opcode::Eq,3,{A::ref(2),A::constant(42)}},
        {Opcode::Assert,{}, {A::ref(3)}},{Opcode::Return,{}, {A::ref(2)}}}}}};
    M::ExecutionState state;auto pointer=state.memory.allocate(2);state.globals["g"]=pointer;
    state.memory.set(pointer.object,0,Expr::integer(42));state.memory.set(pointer.object,1,Expr::integer(42));
    state.values[0]=x;state.constraints={Expr::binary(Kind::Ge,x,Expr::integer(0)),Expr::binary(Kind::Lt,x,Expr::integer(2))};
    auto memory=M::execute(load,state,&solver);
    auto safety=M::check(memory,solver);assert(memory.complete&&memory.completed.size()==2&&!safety.has_counterexample&&!safety.inconclusive);
    // No concrete allocation/index cap: positive symbolic extent and
    // offset bounded by assumptions, verified using Henpeck's own kernel.
    ir::Function sparse{"sparse_symbolic",0,{0,1},{{0,{
        {Opcode::Alloc,2,{A::ref(0)}},{Opcode::Store,{}, {A::ref(2),A::constant(77),A::ref(1)}},
        {Opcode::Load,3,{A::ref(2),A::ref(1)}},{Opcode::Eq,4,{A::ref(3),A::constant(77)}},
        {Opcode::Assert,{}, {A::ref(4)}},{Opcode::Return,{}, {A::ref(3)}}}}}};
    M::ExecutionState symbolic;symbolic.values[0]=x;symbolic.values[1]=y;
    symbolic.constraints={Expr::binary(Kind::Gt,x,Expr::integer(0)),
        Expr::binary(Kind::Ge,y,Expr::integer(0)),Expr::binary(Kind::Lt,y,x)};
    auto sr=M::execute(sparse,symbolic,&solver);
    auto ss=M::check(sr,solver);
    assert(sr.complete&&sr.completed.size()==1&&!ss.has_counterexample&&!ss.inconclusive);
    assert(sr.completed[0].memory.objects().begin()->second.writes.size()==1);
    #if __has_include(<gmpxx.h>) && defined(WETSTONE_TEST_POLY_PROOF)
    ai::poly::Polyhedron poly;
    poly.add({{{0,1},{1,1}},ai::poly::Rational("11/2")});
    poly.add({{{1,-1}},-2});
    ai::poly::Constraint bound{{{0,1}},4};
    auto pcert=h::certify_integer_bound(poly,bound);assert(pcert&&h::replay_integer_bound(poly,bound,*pcert));
    auto stronger=bound;stronger.rhs=2;assert(!h::replay_integer_bound(poly,stronger,*pcert));
#endif
    std::cout<<"Wetstone Henpeck certificate tests passed\n";
}
