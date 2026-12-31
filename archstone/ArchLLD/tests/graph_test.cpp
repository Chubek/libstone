#include <archlld/graph.hpp>
#include <stdexcept>
#include <iostream>
using namespace archlld;
int main(){DependencyGraph g;g.edge("a","b","requires");g.edge("b","c","requires");g.edge("c","b","requires");g.vertex("alone");
  if(g.affected("c")!=std::vector<std::string>{"a","b","c"}||g.components().size()!=3||g.gbin().size()<14||g.dot().find("requires")==std::string::npos)throw std::runtime_error("graph analysis failed");
  std::cout<<"Grafitt dependency checks passed\n";
}
