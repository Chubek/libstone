#pragma once
#include "IFDS.hpp"
#include <limits>
namespace wetstone::interprocedural {
// Dyck reachability over a finite exploded supergraph. A balanced summary
// is an arbitrary matched call/return path, not a bounded call string.
struct ExplodedPoint {
    unsigned node,fact;
    friend auto operator<=>(const ExplodedPoint&,const ExplodedPoint&)=default;
};
struct UnboundedResult {
    std::set<ExplodedPoint> reachable;
    std::set<std::pair<ExplodedPoint,ExplodedPoint>> balanced;
    bool complete=true;
};
inline UnboundedResult tabulate(const std::map<unsigned,std::vector<Edge>>& graph,
                                const std::set<unsigned>& facts,
                                const std::set<ExplodedPoint>& seeds,
                                const Flow& flow,std::size_t budget=1000000){
    using P=ExplodedPoint;
    struct Arc{P from,to;unsigned key;};
    UnboundedResult out;
    std::set<unsigned> nodes;
    for(const auto& [n,es]:graph){nodes.insert(n);for(const auto& e:es)nodes.insert(e.target);}
    for(auto s:seeds){if(!facts.contains(s.fact))throw std::invalid_argument("seed fact outside domain");nodes.insert(s.node);}
    std::vector<Arc> calls,returns;
    std::queue<std::pair<P,P>> queue;
    std::map<P,std::set<P>> forward,backward;
    auto add=[&](P a,P b){
        if(out.balanced.emplace(a,b).second){
            forward[a].insert(b);backward[b].insert(a);queue.emplace(a,b);
        }
    };
    auto spend=[&](){if(!budget){out.complete=false;return false;}--budget;return true;};
    for(auto n:nodes)for(auto f:facts){if(!spend())return out;add({n,f},{n,f});}
    for(const auto& [n,es]:graph)for(const auto& e:es)for(auto f:facts){
        if(!spend())return out;
        for(auto g:flow(n,e,f)){
            if(!spend())return out;
            if(!facts.contains(g))throw std::invalid_argument("flow fact outside finite domain");
            Arc a{{n,f},{e.target,g},e.callsite};
            if(e.kind==Edge::Normal)add(a.from,a.to);else if(e.kind==Edge::Call)calls.push_back(a);else returns.push_back(a);
        }
    }
    std::map<P,std::vector<Arc>> incoming_calls,outgoing_returns;
    for(auto a:calls)incoming_calls[a.to].push_back(a);
    for(auto a:returns)outgoing_returns[a.from].push_back(a);
    while(!queue.empty()){
        if(!spend())return out;
        auto [a,b]=queue.front();queue.pop();
        // Snapshot because add() may extend these sets.
        auto before=backward[a],after=forward[b];
        for(auto x:before){if(!spend())return out;add(x,b);}
        for(auto y:after){if(!spend())return out;add(a,y);}
        for(const auto& c:incoming_calls[a])for(const auto& r:outgoing_returns[b]){
            if(!spend())return out;
            if(c.key==r.key)add(c.from,r.to);
        }
    }
    // Prefix reachability: every valid prefix decomposes into balanced
    // segments separated by unmatched calls. Unmatched returns are forbidden.
    std::queue<P> pending;
    auto reach=[&](P p){if(out.reachable.insert(p).second)pending.push(p);};
    for(auto s:seeds)reach(s);
    std::map<P,std::vector<P>> push;
    for(auto a:calls)push[a.from].push_back(a.to);
    while(!pending.empty()){
        auto a=pending.front();pending.pop();
        for(auto b:forward[a]){if(!spend())return out;reach(b);}
        for(auto b:push[a]){if(!spend())return out;reach(b);}
    }
    return out;
}
// Finite IDE: lift fact/value pairs into the exploded graph and join the
// resulting values on each reachable fact. Edge functions must be
// distributive over the supplied finite join semilattice for standard IDE.
struct IDEPoint {unsigned node,fact,value;};
struct IDEFact {unsigned fact,value;friend auto operator<=>(const IDEFact&,const IDEFact&)=default;};
using IDEFlow=std::function<std::set<IDEFact>(unsigned,const Edge&,IDEFact)>;
struct IDEResult {std::map<ExplodedPoint,unsigned> values;bool complete=true;};
inline IDEResult tabulate_ide(const std::map<unsigned,std::vector<Edge>>& graph,
    const std::set<unsigned>& facts,const std::set<unsigned>& values,
    const std::vector<IDEPoint>& seeds,const IDEFlow& flow,
    const std::function<unsigned(unsigned,unsigned)>& join,std::size_t budget=1000000){
    std::map<IDEFact,unsigned> encoded;std::vector<IDEFact> decoded;
    for(auto f:facts)for(auto v:values){
        if(decoded.size()>=budget||decoded.size()>=std::numeric_limits<unsigned>::max())return {{},false};
        encoded[{f,v}]=static_cast<unsigned>(decoded.size());decoded.push_back({f,v});
    }
    std::set<unsigned> domain;for(const auto& [p,n]:encoded)domain.insert(n);
    std::set<ExplodedPoint> start;for(auto p:seeds)start.insert({p.node,encoded.at({p.fact,p.value})});
    auto r=tabulate(graph,domain,start,[&](unsigned n,const Edge& e,unsigned f){
        std::set<unsigned> out;for(auto p:flow(n,e,decoded.at(f)))out.insert(encoded.at(p));return out;
    },budget);
    IDEResult out;out.complete=r.complete;
    for(auto p:r.reachable){
        auto v=decoded.at(p.fact);auto [it,fresh]=out.values.emplace(ExplodedPoint{p.node,v.fact},v.value);
        if(!fresh){it->second=join(it->second,v.value);if(!values.contains(it->second))throw std::invalid_argument("join outside IDE domain");}
    }
    return out;
}
}
