#pragma once
#include "Tactic.hpp"
namespace Firestone::proof {
inline Tactic first(std::vector<Tactic> tactics){
    return [tactics=std::move(tactics)](const Theory& t,const Judgment& j,const Policy& p,Limits l)->std::optional<Certificate>{
        for(const auto& tactic:tactics)if(auto result=run_tactic(tactic,t,j,p,l))return result;
        return {};
    };
}
inline Tactic restricted(Tactic tactic,Limits cap){
    return [tactic=std::move(tactic),cap](const Theory& t,const Judgment& j,const Policy& p,Limits l){
        l.steps=std::min(l.steps,cap.steps);l.nodes=std::min(l.nodes,cap.nodes);l.bytes=std::min(l.bytes,cap.bytes);
        l.depth=std::min(l.depth,cap.depth);l.bits=std::min(l.bits,cap.bits);l.assignments=std::min(l.assignments,cap.assignments);
        return run_tactic(tactic,t,j,p,l);
    };
}
}
