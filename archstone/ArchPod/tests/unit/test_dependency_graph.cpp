#include "compose/dependency_graph.hpp"
#include <cassert>
#include <iostream>

int main() {
    dompod::compose::DependencyGraph graph;
    graph.add_node("web");
    graph.add_node("db");
    graph.add_node("cache");
    graph.add_edge("web", "db");
    graph.add_edge("web", "cache");

    auto sorted = graph.topological_sort();
    assert(sorted.size() == 3);

    std::cout << "test_dependency_graph: PASSED" << std::endl;
    return 0;
}
