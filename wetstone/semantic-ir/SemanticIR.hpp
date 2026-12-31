#pragma once
#include "../utils/IR.hpp"
#include <memory>
namespace wetstone::semantic {
enum class Kind { Integer, Floating, Pointer, Array, Vector, Structure, Union, Void };
enum class Overflow { Mathematical, Wrap, Trap, Undefined };
enum class Ordering { None, Relaxed, Acquire, Release, AcqRel, SeqCst, Consume };
struct Type {
    Kind kind=Kind::Void; unsigned bits=0; bool signed_integer=false;
    unsigned address_space=0; std::size_t count=0;
    std::vector<Type> members;
    friend bool operator==(const Type&,const Type&)=default;
    void validate() const {
        if((kind==Kind::Integer||kind==Kind::Floating||kind==Kind::Pointer)&&!bits)
            throw std::invalid_argument("missing type width");
        if((kind==Kind::Array||kind==Kind::Vector)&&(members.size()!=1||!count))
            throw std::invalid_argument("invalid aggregate");
        for(const auto& t:members)t.validate();
    }
};
struct Site { ir::BlockId block; std::size_t index; friend auto operator<=>(const Site&,const Site&)=default; };
struct Metadata {
    std::string file; unsigned line=0,column=0;
    std::vector<std::string> expansion;
    Overflow overflow=Overflow::Mathematical; Ordering atomic=Ordering::None;
    std::optional<unsigned> memory_in,memory_out;
    std::optional<ir::BlockId> exceptional_target;
    std::string provenance;
};
struct Function {
    ir::Function body;
    std::map<ir::ValueId,Type> types;
    std::map<Site,Metadata> metadata;
    void validate() const {
        body.validate();
        std::set<ir::ValueId> ids(body.parameters.begin(),body.parameters.end());
        for(const auto& b:body.blocks)for(const auto& i:b.instructions)if(i.result)ids.insert(*i.result);
        for(auto id:ids){auto it=types.find(id);if(it==types.end())throw std::invalid_argument("untyped SSA value");it->second.validate();}
        for(const auto& [id,t]:types)if(!ids.contains(id))throw std::invalid_argument("type of unknown value");
        for(const auto& [site,m]:metadata){
            if(site.index>=body.block(site.block).instructions.size())throw std::invalid_argument("invalid metadata site");
            if(m.exceptional_target&&!body.contains(*m.exceptional_target))throw std::invalid_argument("unknown exception target");
        }
    }
};
// Legacy transfer functions have mathematical-integer semantics, and must
// reject richer metadata before using their results for proofs.
inline bool legacy_compatible(const Function& f){
    f.validate();
    for(const auto& [id,t]:f.types)if(t.kind!=Kind::Integer||t.bits>64||!t.signed_integer)return false;
    for(const auto& [site,m]:f.metadata)if(m.overflow!=Overflow::Mathematical||m.atomic!=Ordering::None||m.exceptional_target||m.memory_in||m.memory_out)return false;
    return true;
}
inline Function lift(ir::Function f){
    Function out;out.body=std::move(f);
    Type t;t.kind=Kind::Integer;t.bits=64;t.signed_integer=true;
    for(auto p:out.body.parameters)out.types.emplace(p,t);
    for(const auto& b:out.body.blocks)for(const auto& i:b.instructions)if(i.result)out.types.emplace(*i.result,t);
    return out;
}
}
