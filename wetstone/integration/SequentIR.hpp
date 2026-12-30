#pragma once
#include "AnalysisBridge.hpp"
#include <sequentir/ir.hpp>
namespace wetstone::integration::sequent {
inline ImportedFunction import_cfg(const sequentir::Function& function){
    using ir::Opcode;
    if(function.joins.empty()||function.joins.size()>=ir::invalid_block)throw std::invalid_argument("invalid SequentIR joins");
    ir::Function f;f.name=function.name;f.entry=0;
    std::map<std::string,ir::BlockId> ids;
    for(const auto& j:function.joins)if(!ids.emplace(j.name,static_cast<ir::BlockId>(ids.size())).second)throw std::invalid_argument("duplicate join");
    ir::ValueId next=0;
    for(const auto& j:function.joins){
        ir::Block b;b.id=ids.at(j.name);
        for(const auto& cut:j.cuts){ir::Instruction inst;inst.opcode=Opcode::Nop;inst.symbol=cut.op;b.instructions.push_back(std::move(inst));}
        ir::Instruction term;using K=sequentir::Transfer::Kind;
        switch(j.exit.kind){
        case K::ret:term.opcode=Opcode::Return;break;
        case K::jump:term.opcode=Opcode::Jump;term.targets={ids.at(j.exit.yes.target)};break;
        case K::branch:{
            ir::Instruction v;v.opcode=Opcode::Input;v.result=next++;b.instructions.push_back(v);
            term.opcode=Opcode::Branch;term.arguments={ir::Operand::ref(*v.result)};
            term.targets={ids.at(j.exit.yes.target),ids.at(j.exit.no.target)};break;
        }}
        b.instructions.push_back(std::move(term));f.blocks.push_back(std::move(b));
    }
    f.validate();return {semantic::lift(std::move(f)),{"SequentIR graph only; cuts abstracted and branch conditions nondeterministic"},false};
}
inline sdk::Report analyze(const sequentir::Function& f,std::size_t budget=10000){
    return analyze_foreign(f,import_cfg,{"cfg","reachability"},budget);
}
}
