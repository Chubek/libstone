#pragma once
#include "ConstantFold.hpp"
#include "Counterexample.hpp"
#include "WrappedInterval.hpp"
#include <functional>

namespace weighstone::ccint {
inline ProofResult prove_affine_equivalence(const Polyhedron& domain,const LinearExpr&a,const LinearExpr&b,AnalysisBudget budget={}){
    return prove_universal(domain,{a-b,Relation::equal,0},budget);
}
enum class MachineExprKind{literal,variable,operation};
struct MachineExpr {
    MachineExprKind kind=MachineExprKind::literal;
    std::optional<BitVector> literal;
    std::string variable;
    IntOp op=IntOp::add;
    std::vector<MachineExpr> operands;
    static MachineExpr constant(BitVector value){MachineExpr e;e.literal=std::move(value);return e;}
    static MachineExpr input(std::string name){if(name.empty())throw std::invalid_argument("empty input");MachineExpr e;e.kind=MachineExprKind::variable;e.variable=std::move(name);return e;}
    static MachineExpr apply(IntOp op,std::vector<MachineExpr> operands){MachineExpr e;e.kind=MachineExprKind::operation;e.op=op;e.operands=std::move(operands);return e;}
};
struct EquivalenceBudget {std::size_t max_points=100000,max_steps=1000000,max_depth=128;};
using MachineEnvironment=std::map<std::string,BitVector>;
inline IntegerResult evaluate_machine_expr(const MachineExpr& e,const IntegerSemantics& semantics,
                                         const MachineEnvironment& env,std::size_t& steps,EquivalenceBudget budget={},std::size_t depth=0){
    if(steps>=budget.max_steps||depth>budget.max_depth)return {};
    ++steps;
    if(e.kind==MachineExprKind::literal){
        if(!e.literal)throw std::invalid_argument("missing machine literal");
        (void)semantics.interpret(*e.literal);return constant_value(*e.literal);
    }
    if(e.kind==MachineExprKind::variable){
        auto v=env.find(e.variable);if(v==env.end())return {};
        (void)semantics.interpret(v->second);return constant_value(v->second);
    }
    const bool unary=e.op==IntOp::neg||e.op==IntOp::bit_not;
    if(e.operands.size()!=(unary?1u:2u))throw std::invalid_argument("machine expression arity");
    auto lhs=evaluate_machine_expr(e.operands[0],semantics,env,steps,budget,depth+1);
    if(!lhs.defined())return lhs;
    return fold_integer(semantics,e.op,lhs,unary?std::nullopt:std::optional<IntegerResult>(
        evaluate_machine_expr(e.operands[1],semantics,env,steps,budget,depth+1)));
}
struct MachineEquivalence {ProofStatus status=ProofStatus::Unknown;std::optional<MachineEnvironment> witness;std::size_t points=0,steps=0;std::string reason;};
// Enumerate the exact independent product of the supplied unsigned modular
// interval sets. Equality compares modeled outcomes (defined bits or
// exceptional status), not machine timing, side effects or external UB.
inline MachineEquivalence prove_machine_equivalence(const IntegerSemantics& semantics,const MachineExpr&a,const MachineExpr&b,
        const std::map<std::string,WrappedInterval>& domain,EquivalenceBudget budget={},bool compare_flags=false){
    MachineEquivalence out;BigInt cardinality=1;
    for(const auto&[name,range]:domain){
        if(name.empty()||range.width()!=semantics.width)throw std::invalid_argument("machine equivalence domain");
        if(range.empty()){out.status=ProofStatus::Unreachable;out.reason="empty operand domain";return out;}
        BigInt count=0;for(const auto&p:range.parts())count+=*p.upper()-*p.lower()+1;cardinality*=count;
    }
    if(cardinality>budget.max_points||domain.size()>budget.max_depth){out.reason="enumeration budget";return out;}
    MachineEnvironment env;std::vector<std::pair<std::string,WrappedInterval>> coordinates(domain.begin(),domain.end());
    bool unknown=false,stop=false;
    std::function<void(std::size_t)> visit=[&](std::size_t i){
        if(stop)return;
        if(i==coordinates.size()){
            ++out.points;
            auto lhs=evaluate_machine_expr(a,semantics,env,out.steps,budget),rhs=evaluate_machine_expr(b,semantics,env,out.steps,budget);
            if(lhs.status==IntStatus::unknown||rhs.status==IntStatus::unknown){unknown=true;if(out.steps>=budget.max_steps)stop=true;return;}
            if(lhs.status!=rhs.status||lhs.value!=rhs.value||(compare_flags&&(lhs.overflow!=rhs.overflow||
                lhs.division_by_zero!=rhs.division_by_zero||lhs.invalid_shift!=rhs.invalid_shift))){
                out.status=ProofStatus::Refuted;out.witness=env;out.reason="different modeled integer outcome";stop=true;
            }
            return;
        }
        const auto&[name,range]=coordinates[i];
        for(const auto& p:range.parts())for(BigInt x=*p.lower();x<=*p.upper()&&!stop;++x){
            env.insert_or_assign(name,BitVector(semantics.width,x));visit(i+1);
        }
    };
    visit(0);
    if(out.status==ProofStatus::Refuted)return out;
    if(!unknown&&!stop){out.status=ProofStatus::Proven;out.reason="complete bounded outcome equivalence";}
    else out.reason="inconclusive expression or evaluation budget";
    return out;
}
}
