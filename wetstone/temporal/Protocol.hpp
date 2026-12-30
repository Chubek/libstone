#pragma once
#include "../utils/IR.hpp"
#include <queue>
namespace wetstone::temporal {
struct Protocol {
    std::string initial;std::set<std::string> accepting;
    std::map<std::pair<std::string,std::string>,std::string> transitions;
    std::set<std::string> alphabet;
};
struct Finding {ir::BlockId block;std::string state,event;friend auto operator<=>(const Finding&,const Finding&)=default;};
struct Result {std::set<Finding> violations;bool complete=true;};
inline Result check(const ir::Function& f,const Protocol& p,std::size_t budget=10000){
    f.validate();if(p.initial.empty())throw std::invalid_argument("missing initial state");
    Result out;using Node=std::pair<ir::BlockId,std::string>;
    std::queue<Node> q;std::set<Node> seen;q.emplace(f.entry,p.initial);seen.emplace(f.entry,p.initial);
    while(!q.empty()){
        if(!budget--){out.complete=false;break;}
        auto [b,state]=q.front();q.pop();bool valid=true;
        for(const auto& i:f.block(b).instructions)if(i.opcode==ir::Opcode::Call&&p.alphabet.contains(i.symbol)){
            auto t=p.transitions.find({state,i.symbol});
            if(t==p.transitions.end()){out.violations.insert({b,state,i.symbol});valid=false;break;}state=t->second;
        }
        if(!valid)continue;
        auto next=f.successors(b);if(next.empty()&&!p.accepting.contains(state))out.violations.insert({b,state,"<exit>"});
        for(auto s:next)if(seen.emplace(s,state).second)q.emplace(s,state);
    }return out;
}
}
