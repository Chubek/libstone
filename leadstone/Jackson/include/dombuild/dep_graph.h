#ifndef DOMBUILD_DEP_GRAPH_H
#define DOMBUILD_DEP_GRAPH_H

#include "dombuild/types.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>

namespace dombuild {

struct DepNode {
    std::string name;
    BuildTarget target;
    std::vector<std::string> dependencies;
    std::vector<std::string> dependents;
    bool visited = false;
    bool in_stack = false;
};

class DependencyGraph {
public:
    DependencyGraph() = default;

    void add_node(const BuildTarget &target);
    void add_dependency(const std::string &from, const std::string &to);
    DepNode *find_node(const std::string &name);

    bool has_cycle() const;
    std::vector<std::string> topological_sort() const;
    std::vector<std::string> ready_nodes() const;

    const std::unordered_map<std::string, DepNode> &nodes() const { return nodes_; }
    int node_count() const { return static_cast<int>(nodes_.size()); }

private:
    std::unordered_map<std::string, DepNode> nodes_;
    bool dfs_cycle(const std::string &name, std::unordered_set<std::string> &visited,
                   std::unordered_set<std::string> &stack) const;
};

} // namespace dombuild

#endif // DOMBUILD_DEP_GRAPH_H
