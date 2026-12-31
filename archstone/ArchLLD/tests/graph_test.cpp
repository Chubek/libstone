#include <archlld/graph.hpp>
#include <stdexcept>
#include <iostream>
using namespace archlld;
int main(){DependencyGraph g;g.edge("a","b","requires");g.edge("b","c","requires");g.edge("c","b","requires");g.vertex("alone");
  if(g.affected("c")!=std::vector<std::string>{"a","b","c"}||g.components().size()!=3||g.gbin().size()<14||g.dot().find("requires")==std::string::npos)throw std::runtime_error("graph analysis failed");
  DependencyGraph small;small.vertex("z");small.vertex("z");small.edge("a","b","x");small.edge("a","b","y");small.edge("b","a","x");small.edge("c","c","x");
  if(small.components()!=std::vector<std::vector<std::string>>{{"a","b"},{"c"},{"z"}})throw std::runtime_error("SCC semantics failed");
  DependencyGraph chain;
  for(int i=0;i<50000;++i)chain.edge(std::to_string(i),std::to_string(i+1),"x");
  if(chain.components().size()!=50001)throw std::runtime_error("deep chain SCC failed");
  chain.edge("50000","0","x");
  auto cycle=chain.components();
  if(cycle.size()!=1||cycle.front().size()!=50001)throw std::runtime_error("deep cycle SCC failed");
  unsigned seed=17;
  for(int trial=0;trial<100;++trial){
    DependencyGraph sample;bool reach[8][8]{};
    for(int i=0;i<8;++i){sample.vertex(std::to_string(i));reach[i][i]=true;}
    for(int i=0;i<8;++i)for(int j=0;j<8;++j){
      seed=seed*1664525u+1013904223u;
      if(seed%7==0){sample.edge(std::to_string(i),std::to_string(j),"x");reach[i][j]=true;}
    }
    for(int k=0;k<8;++k)for(int i=0;i<8;++i)for(int j=0;j<8;++j)reach[i][j]|=reach[i][k]&&reach[k][j];
    auto components=sample.components();int group[8];
    for(int c=0;c<(int)components.size();++c)for(auto& v:components[c])group[std::stoi(v)]=c;
    for(int i=0;i<8;++i)for(int j=0;j<8;++j)if((group[i]==group[j])!=(reach[i][j]&&reach[j][i]))throw std::runtime_error("SCC reachability mismatch");
  }
  std::cout<<"Grafitt dependency checks passed\n";
}
