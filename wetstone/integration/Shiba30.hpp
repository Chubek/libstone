#pragma once
#include "AnalysisBridge.hpp"
#include <shiba30/cfg.hpp>
#include <shiba30/pass_manager.hpp>
#include <libir/SimpleSSAGraph.hpp>
#include "../utils/SSAValidation.hpp"
namespace wetstone::integration::shiba {
inline ImportedFunction import_cfg(const shiba30::control_flow_graph& g,std::string name){
    using ir::Opcode;
    ir::Function f;f.name=std::move(name);
    if(g.blocks.empty()||g.entry>=g.blocks.size()||g.blocks.size()>=ir::invalid_block)throw std::invalid_argument("invalid Shiba30 CFG");
    f.entry=static_cast<ir::BlockId>(g.entry);
    ir::ValueId next=0;
    for(std::size_t n=0;n<g.blocks.size();++n){
        const auto& b=g.blocks[n];ir::Block out;out.id=static_cast<ir::BlockId>(n);ir::Instruction t;
        for(auto s:b.successors){if(s>=g.blocks.size())throw std::invalid_argument("invalid Shiba30 edge");t.targets.push_back(static_cast<ir::BlockId>(s));}
        switch(b.term){
        case shiba30::terminator::jump:t.opcode=Opcode::Jump;break;
        case shiba30::terminator::branch:{
            ir::Instruction cond;cond.opcode=Opcode::Input;cond.result=next++;
            cond.symbol="shiba_condition_origin_"+std::to_string(b.origin);out.instructions.push_back(cond);
            t.opcode=Opcode::Branch;t.arguments.push_back(ir::Operand::ref(*cond.result));break;
        }
        case shiba30::terminator::return_:case shiba30::terminator::exit:
            if(!t.targets.empty())throw std::invalid_argument("unexpected exit successor");t.opcode=Opcode::Return;break;
        }
        t.symbol="shiba_origin_"+std::to_string(b.origin);out.instructions.push_back(std::move(t));f.blocks.push_back(std::move(out));
    }
    f.validate();return {semantic::lift(std::move(f)),{"Shiba30 structural CFG; conditions abstracted; statement semantics are omitted"},false};
}
inline sdk::Report analyze(const shiba30::control_flow_graph& graph,std::string name,std::size_t budget=10000){
    return analyze_foreign(graph,[&](const auto& g){return import_cfg(g,name);},{"cfg","reachability"},budget);
}
// Checked Shiba30 SSA artifacts expose a Firestone SimpleSSAGraph. Import its
// actual values, types and predecessor edges. Signedness/overflow information
// is not provided by LibIR itself; clients must supply stronger semantics before
// using mathematical-integer analyses as proofs.
inline ImportedFunction import_ssa(const firestone::ir::SimpleSSAGraph& graph,std::string name,unsigned pointer_bits=0){
    namespace fi=firestone::ir;using W=ir::Opcode;using F=fi::Opcode;
    if(!graph.verify().empty())throw std::invalid_argument("invalid Shiba30/Firestone SSA graph");
    auto id=[](std::size_t n){if(n>=ir::invalid_value)throw std::invalid_argument("SSA id out of range");return static_cast<ir::ValueId>(n);};
    semantic::Function f;f.body.name=std::move(name);f.body.entry=id(graph.cfg().entry());
    for(const auto& [v,d]:graph.definitions()){
        semantic::Type t;auto source=graph.type(v);
        switch(source.kind){
        case fi::TypeKind::Integer:t.kind=semantic::Kind::Integer;t.bits=source.bits;break;
        case fi::TypeKind::Float:t.kind=semantic::Kind::Floating;t.bits=source.bits;break;
        case fi::TypeKind::Pointer:if(!pointer_bits)throw std::invalid_argument("SSA pointer width requires target ABI");t.kind=semantic::Kind::Pointer;t.bits=pointer_bits;break;
        default:throw std::invalid_argument("unsupported SSA type");
        }
        f.types.emplace(id(v),t);if(d.parameter)f.body.parameters.push_back(id(v));
    }
    const std::map<F,W> ops{{F::Constant,W::Constant},{F::Copy,W::Copy},{F::Add,W::Add},{F::Sub,W::Sub},
        {F::Mul,W::Mul},{F::Div,W::Div},{F::Mod,W::Mod},{F::And,W::BitAnd},{F::Or,W::BitOr},{F::Xor,W::BitXor},
        {F::Shl,W::Shl},{F::Shr,W::Shr},{F::Neg,W::Neg},{F::Eq,W::Eq},{F::Ne,W::Ne},{F::Lt,W::Lt},
        {F::Le,W::Le},{F::Gt,W::Gt},{F::Ge,W::Ge},{F::Phi,W::Phi},{F::Load,W::Load},{F::Store,W::Store},
        {F::Call,W::Call},{F::Jump,W::Jump},{F::Branch,W::Branch},{F::Return,W::Return}};
    for(auto b:graph.cfg().blocks()){
        ir::Block block;block.id=id(b);
        for(const auto& source:graph.cfg().block(b).instructions){
            ir::Instruction i;auto op=ops.find(source.opcode);
            if(op==ops.end()){
                if(!source.result)throw std::invalid_argument("unmodeled SSA effect");
                i.opcode=W::Input;
            }else i.opcode=op->second;
            if(source.result)i.result=id(*source.result);
            i.symbol=source.annotation;
            if(op!=ops.end())for(const auto& operand:source.operands){
                if(operand.kind==fi::OperandKind::Value)i.arguments.push_back(ir::Operand::ref(id(operand.value)));
                else if(operand.kind==fi::OperandKind::Integer)i.arguments.push_back(ir::Operand::constant(operand.integer));
                else if(operand.kind==fi::OperandKind::Symbol&&i.opcode==W::Call)i.symbol=operand.symbol;
                else throw std::invalid_argument("unsupported SSA immediate");
            }
            for(auto t:source.targets)i.targets.push_back(id(t));
            for(auto t:source.incoming_blocks)i.phi_predecessors.push_back(id(t));
            semantic::Metadata m;m.provenance=source.annotation;m.overflow=semantic::Overflow::Undefined;
            f.metadata[{block.id,block.instructions.size()}]=std::move(m);
            block.instructions.push_back(std::move(i));
        }f.body.blocks.push_back(std::move(block));
    }
    f.validate();ir::verify_ssa(f.body);
    return {std::move(f),{"LibIR signedness and arithmetic overflow semantics require source/ABI evidence; unmodeled values are abstracted"},false};
}
template<class ShibaSSAArtifact>
inline ImportedFunction import_artifact(const ShibaSSAArtifact& artifact,std::string name,unsigned pointer_bits=0){
    return import_ssa(artifact.graph(),std::move(name),pointer_bits);
}

// Native Shiba30 pass-manager integration. These analysis-only passes are
// cached per unit and do not invalidate or transform the compiler artifact.
using ReportSink=std::function<void(const sdk::Report&)>;
inline void add_cfg_pass(shiba30::pass_manager<shiba30::control_flow_graph>& manager,
                         std::string name,ReportSink sink,std::size_t budget=10000){
    if(!sink)throw std::invalid_argument("missing Wetstone report sink");
    auto key="wetstone.cfg:"+name+":"+std::to_string(budget);
    manager.add(key,[name=std::move(name),key,sink=std::move(sink),budget]
        (auto& graph,shiba30::analysis_manager& cache){
            const auto& report=cache.get<sdk::Report>(key,[&]{return analyze(graph,name,budget);});
            sink(report);return false;
        });
}
inline void add_ssa_pass(shiba30::pass_manager<firestone::ir::SimpleSSAGraph>& manager,
                         std::string name,unsigned pointer_bits,ReportSink sink,std::size_t budget=10000){
    if(!sink)throw std::invalid_argument("missing Wetstone report sink");
    auto key="wetstone.ssa:"+name+":"+std::to_string(pointer_bits)+":"+std::to_string(budget);
    manager.add(key,[name=std::move(name),key,pointer_bits,sink=std::move(sink),budget]
        (auto& graph,shiba30::analysis_manager& cache){
            const auto& report=cache.get<sdk::Report>(key,[&]{
                return analyze_foreign(graph,[&](const auto& g){return import_ssa(g,name,pointer_bits);},
                    {"cfg","reachability","lifetime","assertions"},budget);
            });
            sink(report);return false;
        });
}

}
