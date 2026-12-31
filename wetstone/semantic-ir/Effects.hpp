#pragma once
#include "Verifier.hpp"
namespace wetstone::semantic {
inline EffectSet instruction_effects(const ir::Instruction& i,const Metadata& m={}){
    using O=ir::Opcode;EffectSet e;
    if(m.atomic!=Ordering::None)e.add(Effect::Atomic);
    if(m.exceptional_target)e.add(Effect::Throw);
    if(arithmetic(i.opcode)){
        if(m.overflow==Overflow::Trap)e.add(Effect::Trap);
        if(m.overflow==Overflow::Undefined)e.add(Effect::Undefined);
    }
    switch(i.opcode){
    case O::Div:case O::Mod:case O::Shl:case O::Shr:
        e.add(m.overflow==Overflow::Trap?Effect::Trap:Effect::Undefined);break;
    case O::Load:e.add(Effect::Read);e.add(Effect::Undefined);e.add(Effect::Trap);break;
    case O::Store:e.add(Effect::Write);e.add(Effect::Undefined);e.add(Effect::Trap);break;
    case O::Alloc:e.add(Effect::Allocate);e.add(Effect::Write);e.add(Effect::Trap);break;
    case O::Free:e.add(Effect::Free);e.add(Effect::Write);e.add(Effect::Undefined);break;
    case O::Call:e=EffectSet::all();break; // local classification without call resolution
    case O::Input:case O::Sanitize:e.add(Effect::Observe);break;
    case O::Assert:e.add(Effect::Observe);e.add(Effect::Trap);break;
    case O::Assume:e.add(Effect::Control);e.add(Effect::Observe);break;
    case O::Return:case O::Jump:case O::Branch:e.add(Effect::Control);break;
    default:break;
    }
    return e;
}
inline bool cfg_may_cycle(const ControlFlow& g){
    std::map<Point,std::size_t> degree;std::deque<Point> queue;
    for(auto p:g.reachable){
        std::size_t n=0;for(const auto& e:g.incoming.at(p))if(g.reachable.contains(e.from))++n;
        degree[p]=n;if(!n)queue.push_back(p);
    }
    std::size_t removed=0;
    while(!queue.empty()){
        auto p=queue.front();queue.pop_front();++removed;
        for(const auto& e:g.outgoing.at(p))if(!--degree.at(e.to))queue.push_back(e.to);
    }
    return removed!=degree.size();
}
struct FunctionEffects {
    std::map<std::string,EffectSet> local,transitive;
    std::map<std::string,std::set<std::string>> direct_calls;
    // Explicitly records which user-supplied contracts were relied on.
    std::set<std::string> assumed_externals;
};
inline FunctionEffects analyze_effects(const Module& m,bool trust_external_contracts=false){
    verify_module(m);FunctionEffects result;
    std::map<std::string,std::set<std::string>> callers,internal;
    for(const auto& [name,ext]:m.externals){
        auto e=trust_external_contracts&&ext.assumed_effects?*ext.assumed_effects:EffectSet::all();
        if(trust_external_contracts&&ext.assumed_effects)result.assumed_externals.insert(name);
        result.local[name]=result.transitive[name]=e;
    }
    for(const auto& [name,def]:m.functions){
        auto& calls=result.direct_calls[name];auto& deps=internal[name];
        EffectSet local;const auto& f=def.function;
        for(const auto& b:f.body.blocks)for(std::size_t n=0;n<b.instructions.size();++n){
            const auto& i=b.instructions[n];Metadata meta;
            if(auto it=f.metadata.find({b.id,n});it!=f.metadata.end())meta=it->second;
            if(i.opcode==ir::Opcode::Call){
                local.add(Effect::Call);if(meta.exceptional_target)local.add(Effect::Throw);
                calls.insert(i.symbol);callers[i.symbol].insert(name);
                if(m.functions.contains(i.symbol))deps.insert(i.symbol);
            }else local.include(instruction_effects(i,meta));
        }
        if(cfg_may_cycle(ControlFlow(f)))local.add(Effect::Diverge);
        result.local[name]=result.transitive[name]=local;
    }
    // Eliminate call-graph leaves. Every remaining procedure can reach a
    // recursive cycle; this is a may-diverge flag, not a termination claim.
    std::map<std::string,std::size_t> remaining;
    std::deque<std::string> leaves;
    for(const auto& [name,callees]:internal){remaining[name]=callees.size();if(callees.empty())leaves.push_back(name);}
    while(!leaves.empty()){
        auto name=leaves.front();leaves.pop_front();
        for(const auto& caller:callers[name])if(remaining.at(caller)&&!--remaining.at(caller))leaves.push_back(caller);
    }
    for(const auto& [name,n]:remaining)if(n)result.transitive[name].add(Effect::Diverge);
    // Finite monotone union. Each effect bit can be introduced once per node.
    std::deque<std::string> work;std::set<std::string> queued;
    for(const auto& [name,e]:result.transitive){work.push_back(name);queued.insert(name);}
    while(!work.empty()){
        auto callee=work.front();work.pop_front();queued.erase(callee);
        for(const auto& caller:callers[callee])
            if(result.transitive[caller].include(result.transitive.at(callee))&&queued.insert(caller).second)work.push_back(caller);
    }
    return result;
}
}
