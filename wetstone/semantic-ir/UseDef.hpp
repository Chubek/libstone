#pragma once
#include "ControlFlow.hpp"
namespace wetstone::semantic {
struct Definition {std::optional<Site> instruction;Point available;};
struct Use {Site instruction;std::size_t argument;Point evaluation;bool phi_edge=false;};
struct UseDef {
    std::map<ir::ValueId,Definition> definitions;
    std::map<ir::ValueId,std::vector<Use>> uses;
    explicit UseDef(const Function& f,const ControlFlow& g){
        for(auto p:f.body.parameters)definitions.emplace(p,Definition{{},g.entry});
        for(const auto& b:f.body.blocks)for(std::size_t i=0;i<b.instructions.size();++i)
            if(auto r=b.instructions[i].result)definitions.emplace(*r,Definition{Site{b.id,i},Point{b.id,i+1}});
        for(const auto& b:f.body.blocks)for(std::size_t i=0;i<b.instructions.size();++i){
            const auto& ins=b.instructions[i];
            for(std::size_t k=0;k<ins.arguments.size();++k)if(!ins.arguments[k].is_constant){
                auto id=ins.arguments[k].value;if(!definitions.contains(id))throw std::invalid_argument("undefined semantic SSA value");
                bool phi=ins.opcode==ir::Opcode::Phi;
                uses[id].push_back({{b.id,i},k,phi?g.exits.at(ins.phi_predecessors.at(k)):Point{b.id,i},phi});
            }
        }
    }
};
inline void verify_point_ssa(const Function& f,const ControlFlow& g) {
    if(!g.incoming.at(g.entry).empty())throw std::invalid_argument("strict SSA entry has incoming edges");
    if(g.reachable.size()!=g.outgoing.size())throw std::invalid_argument("strict SSA contains unreachable blocks");
    for(const auto& b:f.body.blocks){
        bool phi=true;
        for(const auto& ins:b.instructions){
            if(ins.opcode!=ir::Opcode::Phi)phi=false;
            else if(!phi||ins.arguments.empty())throw std::invalid_argument("invalid phi prefix");
        }
        if(!b.instructions.empty()&&b.instructions.front().opcode==ir::Opcode::Phi)
            for(const auto& e:g.incoming.at({b.id,0}))
                if(e.kind==EdgeKind::Exceptional)throw std::invalid_argument("exception handler phi requires explicit edge lowering");
    }
    auto ud=UseDef(f,g);auto dom=PointDominance(g);
    for(const auto& [id,uses]:ud.uses)for(const auto& u:uses)
        if(!dom.dominates(ud.definitions.at(id).available,u.evaluation))
            throw std::invalid_argument("semantic SSA definition unavailable on use path");
}
struct Liveness {
    std::map<Point,std::set<ir::ValueId>> live;
    bool complete=true;
    std::size_t steps=0;
};
// Phi operands are read at predecessor exits. A definition kills liveness
// only across its normal Step edge, never the exceptional edge.
inline Liveness liveness(const Function& f,const ControlFlow& g,std::size_t budget=2000000){
    Liveness result;UseDef ud(f,g);
    std::map<Point,std::set<ir::ValueId>> reads;
    std::map<Point,ir::ValueId> kills;
    for(const auto& [id,uses]:ud.uses)for(const auto& u:uses)reads[u.evaluation].insert(id);
    for(const auto& [id,def]:ud.definitions)if(def.instruction)kills[*def.instruction]=id;
    std::deque<Point> queue;std::set<Point> queued;
    for(auto i=g.reverse_postorder.rbegin();i!=g.reverse_postorder.rend();++i){
        result.live[*i]={};queue.push_back(*i);queued.insert(*i);
    }
    while(!queue.empty()){
        if(!budget){result.complete=false;break;}--budget;++result.steps;
        auto p=queue.front();queue.pop_front();queued.erase(p);
        auto next=reads[p];
        for(const auto& e:g.outgoing.at(p)){
            const auto& live=result.live.at(e.to);
            for(auto id:live){
                if(!budget){result.complete=false;return result;}--budget;
                if(e.kind!=EdgeKind::Step||!kills.contains(p)||kills.at(p)!=id)next.insert(id);
            }
        }
        if(next!=result.live.at(p)){
            result.live[p]=std::move(next);
            for(const auto& e:g.incoming.at(p))if(g.reachable.contains(e.from)&&queued.insert(e.from).second)queue.push_back(e.from);
        }
    }
    return result;
}
}
