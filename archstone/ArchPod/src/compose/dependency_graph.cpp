#include "compose/dependency_graph.hpp"
#include <algorithm>
#include <queue>
#include <set>

namespace dompod {
namespace compose {

void DependencyGraph::add_node(const std::string &name) {
    if (adj_.find(name) == adj_.end()) {
        adj_[name] = {};
        in_degree_[name] = 0;
    }
}

void DependencyGraph::add_edge(const std::string &from, const std::string &to) {
    add_node(from);
    add_node(to);
    if (std::find(adj_[from].begin(), adj_[from].end(), to) == adj_[from].end()) {
        adj_[from].push_back(to);
        in_degree_[to]++;
    }
}

std::vector<std::string> DependencyGraph::topological_sort() {
    std::vector<std::string> result;
    std::queue<std::string> q;
    auto in_deg = in_degree_;
    for (const auto &[node, deg] : in_deg) {
        if (deg == 0) q.push(node);
    }
    while (!q.empty()) {
        auto node = q.front(); q.pop();
        result.push_back(node);
        for (const auto &neighbor : adj_[node]) {
            if (--in_deg[neighbor] == 0) {
                q.push(neighbor);
            }
        }
    }
    return result.size() == adj_.size() ? result : std::vector<std::string>{};
}

std::vector<std::vector<std::string>> DependencyGraph::parallel_groups() {
    std::vector<std::vector<std::string>> groups;
    auto deg = in_degree_;
    std::set<std::string> remaining;
    for (const auto &[n, _] : adj_) remaining.insert(n);
    while (!remaining.empty()) {
        std::vector<std::string> ready;
        for (const auto &n : remaining) if (deg[n] == 0) ready.push_back(n);
        if (ready.empty()) return {};
        groups.push_back(ready);
        for (const auto &n : ready) { remaining.erase(n); for (auto v : adj_[n]) --deg[v]; }
    }
    return groups;
}

bool DependencyGraph::has_cycle() {
    return topological_sort().size() != adj_.size();
}

} // namespace compose
} // namespace dompod
