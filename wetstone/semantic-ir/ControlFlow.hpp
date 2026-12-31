#pragma once
#include "SemanticIR.hpp"
#include <deque>
namespace wetstone::semantic {
// Boundary index i is immediately before instruction i; the boundary at
// instructions.size() is after the terminator. An exceptional edge leaves
// the *before* point, so the failing instruction's result is unavailable.
using Point=Site;
enum class EdgeKind { Step, Transfer, Exceptional };
struct FlowEdge {
    Point from,to;EdgeKind kind;
    friend auto operator<=>(const FlowEdge&,const FlowEdge&)=default;
};
struct ControlFlow {
    Point entry{};
    std::map<Point,std::vector<FlowEdge>> incoming,outgoing;
    std::map<ir::BlockId,Point> exits;
    std::set<Point> reachable;
    std::vector<Point> reverse_postorder;
    explicit ControlFlow(const Function& f,std::size_t max_points=32768) {
        std::size_t points=0;
        for(const auto& b:f.body.blocks){
            if(b.instructions.size()>=max_points-points)throw std::length_error("semantic CFG point limit");
            points+=b.instructions.size()+1;
        }
        f.body.validate();entry={f.body.entry,0};
        for(const auto& b:f.body.blocks){
            for(std::size_t i=0;i<=b.instructions.size();++i){incoming[{b.id,i}];outgoing[{b.id,i}];}
            exits[b.id]={b.id,b.instructions.size()};
        }
        auto edge=[&](Point a,Point b,EdgeKind kind){
            if(!incoming.contains(b)||!outgoing.contains(a))throw std::invalid_argument("invalid semantic CFG edge");
            FlowEdge e{a,b,kind};auto& edges=outgoing.at(a);
            if(std::find(edges.begin(),edges.end(),e)==edges.end()){edges.push_back(e);incoming.at(b).push_back(e);}
        };
        for(const auto& b:f.body.blocks){
            for(std::size_t i=0;i<b.instructions.size();++i)edge({b.id,i},{b.id,i+1},EdgeKind::Step);
            for(auto s:f.body.successors(b.id))edge(exits.at(b.id),{s,0},EdgeKind::Transfer);
        }
        for(const auto& [site,m]:f.metadata){
            if(!outgoing.contains(site)||site==exits.at(site.block))throw std::invalid_argument("invalid semantic metadata site");
            if(m.exceptional_target)edge(site,{*m.exceptional_target,0},EdgeKind::Exceptional);
        }
        // Iterative DFS: nesting a large graph cannot exhaust host recursion.
        std::vector<std::pair<Point,std::size_t>> stack{{entry,0}};reachable.insert(entry);
        while(!stack.empty()){
            auto& [p,i]=stack.back();const auto& edges=outgoing.at(p);
            if(i==edges.size()){reverse_postorder.push_back(p);stack.pop_back();continue;}
            auto next=edges[i++].to;if(reachable.insert(next).second)stack.emplace_back(next,0);
        }
        std::reverse(reverse_postorder.begin(),reverse_postorder.end());
    }
    std::vector<FlowEdge> exceptional_edges()const{
        std::vector<FlowEdge> r;
        for(const auto& [p,edges]:outgoing)for(const auto& e:edges)if(e.kind==EdgeKind::Exceptional)r.push_back(e);
        return r;
    }
};

// CHK immediate dominators over instruction boundaries, with a work limit.
// A result exists only for reachable points. No partial dominance result is
// used for checking SSA.
class PointDominance {
    std::map<Point,Point> idom_;
    std::map<Point,std::size_t> rank_,enter_,leave_;
    Point root_;
public:
    explicit PointDominance(const ControlFlow& g,std::size_t budget=4000000):root_(g.entry){
        for(std::size_t i=0;i<g.reverse_postorder.size();++i)rank_[g.reverse_postorder[i]]=i;
        idom_[root_]=root_;
        auto spend=[&](){if(!budget)throw std::length_error("semantic dominance budget");--budget;};
        auto intersect=[&](Point a,Point b){
            while(a!=b){spend();
                if(rank_.at(a)>rank_.at(b))a=idom_.at(a);
                else b=idom_.at(b);
            }return a;
        };
        bool change=true;
        while(change){change=false;
            for(auto p:g.reverse_postorder){spend();if(p==root_)continue;
                std::optional<Point> d;
                for(const auto& e:g.incoming.at(p)){spend();if(idom_.contains(e.from))d=d?intersect(*d,e.from):e.from;}
                if(d&&(!idom_.contains(p)||idom_.at(p)!=*d)){idom_[p]=*d;change=true;}
            }
        }
        if(idom_.size()!=g.reachable.size())throw std::logic_error("incomplete point dominance");
        // Euler intervals of the dominator tree permit constant-time ancestry
        // comparisons after map lookup, rather than walking for every use.
        std::map<Point,std::vector<Point>> children;
        for(const auto& [p,parent]:idom_)if(p!=root_)children[parent].push_back(p);
        std::size_t time=0;std::vector<std::pair<Point,std::size_t>> stack{{root_,0}};
        enter_[root_]=time++;
        while(!stack.empty()){
            auto& [p,k]=stack.back();auto& c=children[p];
            if(k==c.size()){leave_[p]=time++;stack.pop_back();continue;}
            auto child=c[k++];enter_[child]=time++;stack.emplace_back(child,0);
        }
    }
    bool dominates(Point a,Point b)const{
        if(!enter_.contains(a)||!enter_.contains(b))return false;
        return enter_.at(a)<=enter_.at(b)&&leave_.at(b)<=leave_.at(a);
    }
    std::optional<Point> immediate(Point p)const{
        auto i=idom_.find(p);if(i==idom_.end()||p==root_)return {};return i->second;
    }
};
}
