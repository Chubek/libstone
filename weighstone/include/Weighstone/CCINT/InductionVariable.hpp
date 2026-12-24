#pragma once
#include "ScalarEvolution.hpp"
#include <vector>

namespace weighstone::ccint {
using SSAValueId=std::string;
enum class SSAArithmetic { constant, invariant, phi, add, sub, other };
// Representation-independent adapter record. Phi operands are incoming
// values in preheader/latch order, supplied only after CFG/dominance checks.
struct SSAArithmeticNode {
    SSAArithmetic opcode=SSAArithmetic::other;
    std::vector<SSAValueId> operands;
    std::optional<BigInt> constant;
    bool loop_invariant=false;
    std::optional<IntegerSemantics> semantics; // nullopt = mathematical
};
using SSAArithmeticMap=std::map<SSAValueId,SSAArithmeticNode>;
struct InductionVariable {
    SSAValueId phi,initial,update;
    ScalarEvolution evolution;
    std::optional<IntegerSemantics> semantics;
    // Mathematical recurrence is conditional on machine non-overflow.
    bool needs_range_proof()const{return semantics.has_value();}
};
// Recognize phi(init, update), update = phi +/- invariant constant or
// constant + phi. The explicit two-edge loop contract is supplied by IR
// adapters; this helper does not infer reachability or dominance.
inline std::optional<InductionVariable> recognize_induction(const SSAArithmeticMap& nodes,const SSAValueId& phi){
    auto found=nodes.find(phi);if(found==nodes.end())return {};
    const auto& p=found->second;if(p.opcode!=SSAArithmetic::phi||p.operands.size()!=2)return {};
    const auto& init_id=p.operands[0];const auto& update_id=p.operands[1];
    if(init_id==phi||update_id==phi||init_id==update_id)return {};
    auto init=nodes.find(init_id),update=nodes.find(update_id);if(init==nodes.end()||update==nodes.end())return {};
    const auto& a=init->second;const auto& u=update->second;
    if((a.opcode!=SSAArithmetic::constant&&!a.loop_invariant)||a.opcode==SSAArithmetic::phi||u.loop_invariant||
       (u.opcode!=SSAArithmetic::add&&u.opcode!=SSAArithmetic::sub)||u.operands.size()!=2||p.semantics!=u.semantics)return {};
    bool reversed=u.operands[1]==phi;
    if(u.operands[0]!=phi&&(!reversed||u.opcode!=SSAArithmetic::add))return {};
    const auto& step_id=u.operands[u.operands[0]==phi?1:0];if(step_id==phi)return {};
    auto step=nodes.find(step_id);
    if(step==nodes.end()||step->second.opcode!=SSAArithmetic::constant||!step->second.constant)return {};
    BigInt delta=*step->second.constant;
    if(p.semantics&&!p.semantics->fits(delta))return {};
    if(u.opcode==SSAArithmetic::sub)delta=-delta;
    if(a.opcode==SSAArithmetic::constant&&(!a.constant||(p.semantics&&!p.semantics->fits(*a.constant))))return {};
    LinearExpr initial=a.opcode==SSAArithmetic::constant?LinearExpr(*a.constant):LinearExpr::variable(init_id);
    return InductionVariable{phi,init_id,update_id,{std::move(initial),delta},p.semantics};
}
inline bool prove_induction_valid(const InductionVariable& iv,const VariableRanges& parameters,const BigInt& updates){
    if(updates<0)throw std::invalid_argument("negative update count");
    return !iv.semantics||recurrence_representable(iv.evolution,parameters,Interval(0,updates),*iv.semantics);
}
}
