#pragma once
#include <functional>
#include <map>
#include <queue>
#include <set>
#include <stdexcept>
#include <vector>
namespace wetstone::interprocedural {
// Finite distributive subset problem over a caller-supplied supergraph.
// Matched call/return paths use bounded call strings; overflow is explicit.
struct Edge {unsigned target; enum Kind { Normal, Call, Return } kind=Normal; unsigned callsite=0;};
struct Point {unsigned node,fact;std::vector<unsigned> stack;friend auto operator<=>(const Point&,const Point&)=default;};
struct IFDSResult {std::set<Point> reachable; bool complete=true;};
using Flow=std::function<std::set<unsigned>(unsigned,const Edge&,unsigned)>;
inline IFDSResult solve_ifds(const std::map<unsigned,std::vector<Edge>>& graph,
                             const std::set<Point>& seed,const Flow& flow,
                             std::size_t budget=100000,std::size_t depth=8){
    IFDSResult out;std::queue<Point> q;
    for(const auto& p:seed)if(out.reachable.insert(p).second)q.push(p);
    while(!q.empty()){
        if(!budget--){out.complete=false;break;}auto p=q.front();q.pop();
        auto it=graph.find(p.node);if(it==graph.end())continue;
        for(const auto& edge:it->second){auto stack=p.stack;
            if(edge.kind==Edge::Call){if(stack.size()>=depth){out.complete=false;continue;}stack.push_back(edge.callsite);}
            if(edge.kind==Edge::Return){if(stack.empty()||stack.back()!=edge.callsite)continue;stack.pop_back();}
            for(auto fact:flow(p.node,edge,p.fact)){Point next{edge.target,fact,stack};if(out.reachable.insert(next).second)q.push(next);}
        }
    }return out;
}
}
