#pragma once
#include <map>
#include <set>
#include <vector>
#include <stdexcept>
namespace wetstone::termination {
enum class Change:unsigned { Unknown, NonIncreasing, Decreasing };
struct Graph {
    unsigned from,to;std::size_t rows,cols;std::vector<Change> cells;
    friend auto operator<=>(const Graph&,const Graph&)=default;
};
inline Graph compose(const Graph& a,const Graph& b){
    if(a.to!=b.from||a.cols!=b.rows)throw std::invalid_argument("incompatible size-change graphs");
    Graph c{a.from,b.to,a.rows,b.cols,std::vector<Change>(a.rows*b.cols)};
    for(std::size_t i=0;i<a.rows;++i)for(std::size_t j=0;j<b.cols;++j)for(std::size_t k=0;k<a.cols;++k){
        auto x=a.cells[i*a.cols+k],y=b.cells[k*b.cols+j];
        if(x==Change::Unknown||y==Change::Unknown)continue;
        auto& z=c.cells[i*c.cols+j];z=std::max(z,std::max(x,y));
    }return c;
}
struct Result {bool terminates=false,complete=false;};
inline Result check(std::set<Graph> graphs,std::size_t budget=100000){
    std::map<unsigned,std::size_t> arity;
    auto bind=[&](unsigned f,std::size_t n){auto [it,inserted]=arity.emplace(f,n);if(it->second!=n)throw std::invalid_argument("arity mismatch");};
    for(const auto& g:graphs){if(g.rows&&g.cols>g.cells.max_size()/g.rows)throw std::invalid_argument("matrix overflow");
        if(g.cells.size()!=g.rows*g.cols)throw std::invalid_argument("invalid matrix");bind(g.from,g.rows);bind(g.to,g.cols);}
    bool changed=true;while(changed){changed=false;auto snapshot=graphs;
        for(const auto& a:snapshot)for(const auto& b:snapshot)if(a.to==b.from){
            if(!budget)return {};--budget;changed|=graphs.insert(compose(a,b)).second;
        }}
    for(const auto& g:graphs)if(g.from==g.to&&compose(g,g)==g){
        bool descent=false;for(std::size_t i=0;i<g.rows;++i)descent|=g.cells[i*g.cols+i]==Change::Decreasing;
        if(!descent)return {false,true};
    }return {true,true};
}
}
