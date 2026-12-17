#ifndef DOMPOD_COMPOSE_DEPENDENCY_GRAPH_HPP
#define DOMPOD_COMPOSE_DEPENDENCY_GRAPH_HPP

#include <string>
#include <vector>
#include <map>

namespace dompod {
namespace compose {

class DependencyGraph {
public:
    void add_node(const std::string &name);
    void add_edge(const std::string &from, const std::string &to);
    std::vector<std::string> topological_sort();
    std::vector<std::vector<std::string>> parallel_groups();

private:
    std::map<std::string, std::vector<std::string>> adj_;
    std::map<std::string, int> in_degree_;
    bool has_cycle();
};

} // namespace compose
} // namespace dompod

#endif
