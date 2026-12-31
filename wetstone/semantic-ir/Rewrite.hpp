#pragma once
#include "IntegerSemantics.hpp"
namespace wetstone::semantic {
// Structural, not a semantic-equivalence claim: replace SSA uses only when
// the types match and every resulting use remains dominated. On failure the
// input module is unchanged.
inline std::size_t replace_uses(Module& m,const std::string& name,ir::ValueId from,ir::ValueId to){
    verify_module(m);auto& current=m.functions.at(name);
    if(from==to)return 0;
    auto candidate=current;
    if(candidate.function.types.at(from)!=candidate.function.types.at(to))throw std::invalid_argument("replacement type mismatch");
    std::size_t count=0;
    for(auto& b:candidate.function.body.blocks)for(auto& i:b.instructions)for(auto& a:i.arguments)
        if(!a.is_constant&&a.value==from){a=ir::Operand::ref(to);++count;}
    verify_function(m,candidate);current=std::move(candidate);return count;
}
struct FoldReport {std::vector<Site> folded;bool complete=true;std::size_t examined=0;};
// Exact constant propagation in the concrete integer profile. No CFG edge,
// instruction index, memory operation, exceptional site or observable
// operation is removed. All provenance is preserved. Overflow/faulting or
// unrepresentable evaluations are deliberately not folded.
inline FoldReport fold_integer_constants(Module& m,const std::string& name,std::size_t budget=1000000){
    using O=ir::Opcode;
    verify_module(m);auto& current=m.functions.at(name);auto candidate=current;
    auto& f=candidate.function;std::map<ir::ValueId,BitValue> facts;
    FoldReport report;
    auto concrete=[](const Type& t){return t.kind==Kind::Integer&&t.bits<=64&&t.bits;};
    auto get=[&](const ir::Operand& a,const Type& t)->std::optional<BitValue>{
        if(!concrete(t))return {};
        if(a.is_constant)return BitValue::immediate(a.literal,t);
        auto it=facts.find(a.value);if(it==facts.end())return {};return it->second;
    };
    bool change=true;
    while(change){
        change=false;
        for(const auto& block:f.body.blocks)for(std::size_t n=0;n<block.instructions.size();++n){
            if(!budget){report.complete=false;return report;}--budget;++report.examined;
            const auto& i=block.instructions[n];if(!i.result||facts.contains(*i.result))continue;
            const auto& t=f.types.at(*i.result);if(!concrete(t))continue;
            auto meta=f.metadata.find({block.id,n});
            if(meta!=f.metadata.end()&&(meta->second.exceptional_target||meta->second.atomic!=Ordering::None||meta->second.memory_in||meta->second.memory_out))continue;
            std::optional<BitValue> value;
            if(i.opcode==O::Constant||i.opcode==O::Copy)value=get(i.arguments[0],t);
            else if(i.opcode==O::Phi){
                value=get(i.arguments.front(),t);
                for(const auto& a:i.arguments)if(get(a,t)!=value){value.reset();break;}
            }else if(arithmetic(i.opcode)||comparison(i.opcode)||i.opcode==O::Shr||
                     i.opcode==O::BitAnd||i.opcode==O::BitOr||i.opcode==O::BitXor){
                auto op=i.opcode;
                auto operand_type=comparison(op)?f.types.at((i.arguments[0].is_constant?i.arguments[1]:i.arguments[0]).value):t;
                std::vector<BitValue> operands;
                for(std::size_t k=0;k<i.arguments.size();++k){
                    auto a=i.arguments[k];auto expected=operand_type;
                    if(k==1&&(op==O::Shl||op==O::Shr))expected=a.is_constant?integer_type(64,true):f.types.at(a.value);
                    auto v=get(a,expected);if(!v)break;operands.push_back(*v);
                }
                if(operands.size()==i.arguments.size()){
                    auto e=evaluate_integer(op,operands,meta==f.metadata.end()?Overflow::Mathematical:meta->second.overflow);
                    if(e.status==IntegerStatus::Value)value=e.value;
                }
            }
            if(value){facts.emplace(*i.result,*value);change=true;}
        }
    }
    for(auto& block:f.body.blocks)for(std::size_t n=0;n<block.instructions.size();++n){
        auto& i=block.instructions[n];if(!i.result||i.opcode==O::Constant||i.opcode==O::Phi)continue;
        auto found=facts.find(*i.result);if(found==facts.end())continue;
        auto literal=found->second.as_int64();auto t=f.types.at(*i.result);
        if(!literal||!immediate_fits(*literal,t))continue;
        i.opcode=O::Constant;i.arguments={ir::Operand::constant(*literal)};
        Site site{block.id,n};if(auto meta=f.metadata.find(site);meta!=f.metadata.end())meta->second.overflow=Overflow::Mathematical;
        report.folded.push_back(site);
    }
    verify_function(m,candidate);current=std::move(candidate);return report;
}
}
