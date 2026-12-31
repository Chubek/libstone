#pragma once
#include "Effects.hpp"
#include "MemorySSA.hpp"
namespace wetstone::semantic {
using Partition=std::size_t;
using Versions=std::map<Partition,MemoryId>;
struct PartitionPolicy {
    std::vector<std::string> partitions{"memory"};
    // Certified may-touch sets for individual loads/stores only. Omitted
    // accesses and all calls/allocation/free touch every partition.
    std::map<Site,std::set<Partition>> may_touch;
};
struct EdgeMemoryPhi {
    MemoryId result=0;
    std::map<FlowEdge,MemoryId> inputs;
    bool external_entry=false;
    friend bool operator==(const EdgeMemoryPhi&,const EdgeMemoryPhi&)=default;
};
struct PartitionAccess {
    MemoryId input=0;
    std::optional<MemoryId> normal_output,exceptional_output;
    friend bool operator==(const PartitionAccess&,const PartitionAccess&)=default;
};
struct MemoryGraph {
    std::vector<std::string> partitions;
    std::map<std::pair<ir::BlockId,Partition>,EdgeMemoryPhi> phis;
    std::map<Site,std::map<Partition,PartitionAccess>> accesses;
    std::map<Point,Versions> normal_versions;
    std::map<FlowEdge,Versions> edge_versions;
    friend bool operator==(const MemoryGraph&,const MemoryGraph&)=default;
};
// Exceptional control transfers are keyed by instruction boundary, not just
// predecessor block. A potentially partial write gets a distinct clobber
// on its exceptional edge; a failed read retains the input memory version.
inline MemoryGraph partitioned_memory_ssa(const Function& f,const PartitionPolicy& p={},std::size_t budget=1000000){
    using O=ir::Opcode;
    ControlFlow cfg(f);MemoryGraph r;r.partitions=p.partitions;
    if(p.partitions.empty()||p.partitions.size()>128)throw std::invalid_argument("invalid memory partition count");
    std::set<std::string> names;
    for(const auto& name:p.partitions)if(name.empty()||!names.insert(name).second)throw std::invalid_argument("invalid memory partition name");
    for(const auto& [site,parts]:p.may_touch){
        const auto& op=f.body.block(site.block).instructions.at(site.index).opcode;
        if((op!=O::Load&&op!=O::Store)||parts.empty())throw std::invalid_argument("invalid memory partition hint");
        for(auto part:parts)if(part>=p.partitions.size())throw std::invalid_argument("unknown memory partition");
    }
    std::set<Partition> all;
    for(Partition i=0;i<p.partitions.size();++i)all.insert(i);
    MemoryId next=1;
    auto spend=[&](){if(!budget)throw std::length_error("memory graph budget");--budget;};
    auto token=[&](){spend();if(next==std::numeric_limits<MemoryId>::max())throw std::overflow_error("memory version exhaustion");return next++;};
    auto record=[&](auto& map,const auto& key,const Versions& state){
        for(std::size_t i=0;i<state.size();++i)spend();
        map.emplace(key,state);
    };
    for(const auto& b:f.body.blocks)for(auto part:all)
        r.phis[{b.id,part}]={token(),{},b.id==f.body.entry};
    for(const auto& b:f.body.blocks){
        Versions current;for(auto part:all)current[part]=r.phis.at({b.id,part}).result;
        for(std::size_t n=0;n<b.instructions.size();++n){
            Point site{b.id,n};record(r.normal_versions,site,current);
            const auto& i=b.instructions[n];auto op=i.opcode;
            auto exceptional=current;
            auto meta=f.metadata.find(site);bool can_throw=meta!=f.metadata.end()&&bool(meta->second.exceptional_target);
            if(memory_operation(op)){
                const auto hint=p.may_touch.find(site);
                const auto& parts=hint==p.may_touch.end()?all:hint->second;
                for(auto part:parts){
                    spend();PartitionAccess a{current.at(part),{},{}};
                    if(op!=O::Load){
                        a.normal_output=token();current[part]=*a.normal_output;
                        if(can_throw){a.exceptional_output=token();exceptional[part]=*a.exceptional_output;}
                    }
                    r.accesses[site][part]=a;
                }
            }
            for(const auto& edge:cfg.outgoing.at(site))if(edge.kind==EdgeKind::Exceptional)
                record(r.edge_versions,edge,exceptional);
        }
        auto end=cfg.exits.at(b.id);record(r.normal_versions,end,current);
        for(const auto& edge:cfg.outgoing.at(end))if(edge.kind==EdgeKind::Transfer)record(r.edge_versions,edge,current);
    }
    for(const auto& [edge,state]:r.edge_versions)for(const auto& [part,version]:state){
        spend();r.phis.at({edge.to.block,part}).inputs.emplace(edge,version);
    }
    return r;
}
inline void verify_memory_graph(const Function& f,const PartitionPolicy& p,const MemoryGraph& graph,std::size_t budget=1000000){
    if(partitioned_memory_ssa(f,p,budget)!=graph)throw std::invalid_argument("memory graph inconsistent with semantic IR or partition policy");
}
}
