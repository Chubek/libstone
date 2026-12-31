#include <archlld/graph.hpp>
#include "Grafitt.hpp"
#include <algorithm>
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
    auto g=native(*this);auto s=grafitt::algo::strongly_connected_components(g);
    for(auto& c:s.components)std::sort(c.begin(),c.end());
    std::sort(s.components.begin(),s.components.end());return s.components;
}
std::string DependencyGraph::dot()const{return grafitt::vizz::to_dot(native(*this));}
std::vector<std::uint8_t> DependencyGraph::gbin()const{return grafitt::gbin::serialize(native(*this));}
}
