#pragma once
#include "../utils/IR.hpp"
#include <queue>
namespace wetstone::heap {
// Abstract allocation-site model; potentially aliasing parameters and
// unknown calls are conservatively reported as unknown.
struct Finding {ir::BlockId block;std::size_t index;std::string message;friend auto operator<=>(const Finding&,const Finding&)=default;};
struct State {
    std::map<ir::ValueId,std::set<ir::ValueId>> points;
    std::set<ir::ValueId> live,dead;
    bool unknown=false;
    friend bool operator==(const State&,const State&)=default;
    bool join(const State& b){auto old=*this;for(const auto& [v,o]:b.points)points[v].insert(o.begin(),o.end());
        live.insert(b.live.begin(),b.live.end());dead.insert(b.dead.begin(),b.dead.end());unknown|=b.unknown;return old!=*this;}
};
struct Result {std::set<Finding> findings;std::map<ir::BlockId,State> inputs;bool complete=true;bool unknown=false;};
inline Result analyze(const ir::Function& f,std::size_t budget=10000){
    using ir::Opcode;f.validate();Result out;std::queue<ir::BlockId> q;q.push(f.entry);
    out.inputs[f.entry]={};
    while(!q.empty()){
        if(!budget--){out.complete=false;break;}auto b=q.front();q.pop();auto s=out.inputs.at(b);
        std::size_t n=0;
        for(const auto& i:f.block(b).instructions){
            if(i.opcode==Opcode::Alloc&&i.result){s.points[*i.result]={*i.result};s.live.insert(*i.result);}
            if((i.opcode==Opcode::Copy||i.opcode==Opcode::Phi)&&i.result){
                std::set<ir::ValueId> joined;
                for(auto a:i.arguments)if(!a.is_constant){if(!s.points.contains(a.value))s.unknown=true;else joined.insert(s.points[a.value].begin(),s.points[a.value].end());}
                s.points[*i.result]=std::move(joined);
            }
            if(i.opcode==Opcode::Free||i.opcode==Opcode::Load||i.opcode==Opcode::Store){
                if(i.arguments.empty()||i.arguments[0].is_constant||!s.points.contains(i.arguments[0].value))s.unknown=true;
                else for(auto o:s.points[i.arguments[0].value]){
                    if(s.dead.contains(o))out.findings.insert({b,n,i.opcode==Opcode::Free?"possible double release":"possible use after release"});
                    if(i.opcode==Opcode::Free)s.dead.insert(o); // weak update (site may represent multiple objects)
                }
                if(i.opcode==Opcode::Load||i.opcode==Opcode::Store)s.unknown=true; // pointer-valued memory not modeled
            }
            if(i.opcode==Opcode::Call)s.unknown=true;
            ++n;
        }
        out.unknown|=s.unknown;
        for(auto succ:f.successors(b)){auto [it,fresh]=out.inputs.emplace(succ,s);if(fresh||it->second.join(s))q.push(succ);}
    }return out;
}
}
