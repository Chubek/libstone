#pragma once
#include "Verifier.hpp"
namespace wetstone::semantic {
// Values may be reserved before emitting loop phis/backedge definitions.
// The finished function is structurally verified; verify_module performs
// the full opcode, call, layout, and symbol contract.
class FunctionBuilder {
    DefinitionFunction def_;
    ir::ValueId next_value_=0;
    ir::BlockId next_block_=0;
    std::optional<ir::BlockId> insert_;
    std::set<ir::ValueId> pending_;
    bool finished_=false;
    void open()const{if(finished_)throw std::logic_error("semantic builder finished");}
public:
    FunctionBuilder(std::string name,Signature signature,Linkage linkage=Linkage::External){
        if(name.empty())throw std::invalid_argument("empty function name");
        def_.function.body.name=std::move(name);def_.signature=std::move(signature);def_.linkage=linkage;
        for(const auto& t:def_.signature.parameters){auto p=reserve(t);pending_.erase(p);def_.function.body.parameters.push_back(p);}
    }
    ir::ValueId parameter(std::size_t i)const{return def_.function.body.parameters.at(i);}
    ir::ValueId reserve(Type type){
        open();verify_type(type);if(type.kind==Kind::Void||next_value_==ir::invalid_value)throw std::invalid_argument("invalid SSA value type/id");
        auto id=next_value_++;def_.function.types.emplace(id,std::move(type));pending_.insert(id);return id;
    }
    ir::BlockId block(){
        open();if(next_block_==ir::invalid_block)throw std::length_error("block id exhaustion");
        auto id=next_block_++;def_.function.body.blocks.push_back({id,{}});
        if(!insert_){insert_=id;def_.function.body.entry=id;}return id;
    }
    void position(ir::BlockId b){open();(void)def_.function.body.block(b);insert_=b;}
    Site emit(ir::Instruction ins,std::optional<Metadata> metadata={}){
        open();if(!insert_)throw std::logic_error("no insertion block");
        auto& b=def_.function.body.block(*insert_);
        if(!b.instructions.empty()&&terminates(b.instructions.back().opcode))throw std::logic_error("instruction after terminator");
        if(ins.result&&!pending_.contains(*ins.result))throw std::invalid_argument("result was not reserved or already defined");
        Site site{b.id,b.instructions.size()};
        b.instructions.push_back(std::move(ins));
        if(b.instructions.back().result)pending_.erase(*b.instructions.back().result);
        if(metadata)def_.function.metadata.emplace(site,std::move(*metadata));
        return site;
    }
    ir::ValueId value(ir::Opcode op,Type t,std::vector<ir::Operand> args={},std::optional<Metadata> meta={},std::string symbol={}){
        auto r=reserve(std::move(t));emit({op,r,std::move(args),{},{},std::move(symbol)},std::move(meta));return r;
    }
    void define(ir::ValueId id,ir::Opcode op,std::vector<ir::Operand> args={},std::optional<Metadata> meta={}){
        emit({op,id,std::move(args),{},{},{}},std::move(meta));
    }
    void phi(ir::ValueId id,const std::vector<std::pair<ir::BlockId,ir::Operand>>& incoming){
        ir::Instruction i;i.opcode=ir::Opcode::Phi;i.result=id;
        for(const auto& [b,v]:incoming){i.phi_predecessors.push_back(b);i.arguments.push_back(v);}
        emit(std::move(i));
    }
    void jump(ir::BlockId b){emit({ir::Opcode::Jump,{}, {},{b},{},{}});}
    void branch(ir::Operand test,ir::BlockId yes,ir::BlockId no){emit({ir::Opcode::Branch,{}, {test},{yes,no},{},{}});}
    void ret(std::optional<ir::Operand> value={}){
        ir::Instruction i;i.opcode=ir::Opcode::Return;if(value)i.arguments.push_back(*value);emit(std::move(i));
    }
    DefinitionFunction finish(){
        open();if(!pending_.empty())throw std::invalid_argument("reserved SSA values are undefined");
        def_.function.validate();ControlFlow cfg(def_.function);verify_point_ssa(def_.function,cfg);
        for(const auto& b:def_.function.body.blocks)
            if(b.instructions.empty()||!terminates(b.instructions.back().opcode))throw std::invalid_argument("unterminated builder block");
        finished_=true;return std::move(def_);
    }
};
}
