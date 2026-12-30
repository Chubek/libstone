#pragma once
#include "SemanticIR.hpp"
namespace wetstone::semantic {
using MemoryId=std::size_t;
struct MemoryAccess {MemoryId input;std::optional<MemoryId> output;};
struct MemoryPhi {MemoryId result;std::map<ir::BlockId,MemoryId> inputs;bool external_entry=false;};
struct MemorySSA {
    std::map<ir::BlockId,MemoryPhi> phis;
    std::map<Site,MemoryAccess> accesses;
    std::map<ir::BlockId,MemoryId> exits;
};
// One conservative memory partition. All calls and allocation operations
// clobber it. Each block has an incoming token, even in irreducible loops.
inline MemorySSA memory_ssa(const ir::Function& f){
    f.validate();MemorySSA r;MemoryId next=1;
    for(const auto& b:f.blocks)r.phis[b.id]={next++,{},b.id==f.entry};
    for(const auto& b:f.blocks){
        auto current=r.phis.at(b.id).result;std::size_t index=0;
        for(const auto& i:b.instructions){
            using ir::Opcode;
            bool writes=i.opcode==Opcode::Call||i.opcode==Opcode::Store||i.opcode==Opcode::Alloc||i.opcode==Opcode::Free;
            if(writes){auto output=next++;r.accesses[{b.id,index}]={current,output};current=output;}
            else if(i.opcode==Opcode::Load)r.accesses[{b.id,index}]={current,{}};
            ++index;
        }r.exits[b.id]=current;
    }
    for(auto& [b,p]:r.phis)for(auto pred:f.predecessors(b))p.inputs[pred]=r.exits.at(pred);
    return r;
}
}
