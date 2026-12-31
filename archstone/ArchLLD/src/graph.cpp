#include <archlld/graph.hpp>
#include "Grafitt.hpp"
#include <algorithm>
#include <map>
#include <stdexcept>
namespace archlld {
using G=grafitt::imperative_graph<std::string,std::string>;
static G native(const DependencyGraph& graph,bool reverse=false) {
    if(graph.vertices.size()>1000000||graph.edges.size()>4000000)throw std::runtime_error("graph limit");
    G g(grafitt::direction::directed);
    for(const auto& v:graph.vertices)g.add_vertex(v);
    for(const auto& e:graph.edges)g.add_edge(reverse?e.to:e.from,reverse?e.from:e.to,e.relation);
    return g;
}
void DependencyGraph::vertex(std::string v){vertices.push_back(std::move(v));}
void DependencyGraph::edge(std::string a,std::string b,std::string r){edges.push_back({std::move(a),std::move(b),std::move(r)});}
std::vector<std::string> DependencyGraph::affected(std::string_view root)const{
    auto g=native(*this,true);
    std::vector<std::string> out;
    // Edges point from dependant to dependency; reverse reachability gives impact.
    const std::string key(root);
    if(!g.mem_vertex(key))return out;
    std::set<std::string> seen{key};std::vector<std::string> work{key};
    for(size_t i=0;i<work.size();++i){
        auto v=work[i];g.iter_succ(v,[&](const std::string& n){if(seen.insert(n).second)work.push_back(n);});
    }
    out.assign(seen.begin(),seen.end());return out;
}
std::vector<std::vector<std::string>> DependencyGraph::components()const{
    if(vertices.size()>1000000||edges.size()>4000000)throw std::runtime_error("graph limit");
    // Iterative Kosaraju: a long dependency chain must not consume the C++ stack.
    // As with Grafitt's add_edge, endpoints implicitly create vertices.
    std::map<std::string,std::size_t> ids;
    for(const auto& v:vertices)ids.emplace(v,0);
    for(const auto& e:edges){ids.emplace(e.from,0);ids.emplace(e.to,0);}
    std::vector<std::string> names;names.reserve(ids.size());
    for(auto& [name,id]:ids){id=names.size();names.push_back(name);}
    std::vector<std::vector<std::size_t>> forward(names.size()),reverse(names.size());
    for(const auto& e:edges){auto a=ids.at(e.from),b=ids.at(e.to);forward[a].push_back(b);reverse[b].push_back(a);}
    std::vector<unsigned char> seen(names.size());
    std::vector<std::size_t> order;order.reserve(names.size());
    std::vector<std::pair<std::size_t,std::size_t>> stack;
    for(std::size_t root=0;root<names.size();++root){
        if(seen[root])continue;
        seen[root]=1;stack.emplace_back(root,0);
        while(!stack.empty()){
            auto& [v,i]=stack.back();
            if(i==forward[v].size()){order.push_back(v);stack.pop_back();continue;}
            auto n=forward[v][i++];
            if(!seen[n]){seen[n]=1;stack.emplace_back(n,0);}
        }
    }
    std::fill(seen.begin(),seen.end(),0);
    std::vector<std::vector<std::string>> result;
    std::vector<std::size_t> work;
    for(auto it=order.rbegin();it!=order.rend();++it){
        if(seen[*it])continue;
        result.emplace_back();seen[*it]=1;work.push_back(*it);
        while(!work.empty()){
            auto v=work.back();work.pop_back();result.back().push_back(names[v]);
            for(auto n:reverse[v])if(!seen[n]){seen[n]=1;work.push_back(n);}
        }
        std::sort(result.back().begin(),result.back().end());
    }
    std::sort(result.begin(),result.end());return result;
}
std::string DependencyGraph::dot()const{return grafitt::vizz::to_dot(native(*this));}
std::vector<std::uint8_t> DependencyGraph::gbin()const{return grafitt::gbin::serialize(native(*this));}
}
