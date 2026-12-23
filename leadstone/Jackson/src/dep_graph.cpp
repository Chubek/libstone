#include "dombuild/dep_graph.h"
#include <algorithm>
#include <queue>

namespace dombuild {

void DependencyGraph::add_node(const BuildTarget &target) {
    DepNode node;
    node.name = target.name;
    node.target = target;
    node.dependencies = target.dependencies;
    nodes_[target.name] = std::move(node);
}

void DependencyGraph::add_dependency(const std::string &from, const std::string &to) {
    auto it = nodes_.find(from);
    if (it != nodes_.end()) {
        it->second.dependencies.push_back(to);
    }
    auto jt = nodes_.find(to);
    if (jt != nodes_.end()) {
        jt->second.dependents.push_back(from);
    }
}

DepNode *DependencyGraph::find_node(const std::string &name) {
    auto it = nodes_.find(name);
    return (it != nodes_.end()) ? &it->second : nullptr;
}

bool DependencyGraph::has_cycle() const {
    std::unordered_set<std::string> visited;
    std::unordered_set<std::string> stack;
    for (const auto &kv : nodes_) {
        if (visited.find(kv.first) == visited.end()) {
            if (dfs_cycle(kv.first, visited, stack)) return true;
        }
    }
    return false;
}

bool DependencyGraph::dfs_cycle(const std::string &name,
                                 std::unordered_set<std::string> &visited,
                                 std::unordered_set<std::string> &stack) const {
    visited.insert(name);
    stack.insert(name);

    auto it = nodes_.find(name);
    if (it != nodes_.end()) {
        for (const auto &dep : it->second.dependencies) {
            if (stack.find(dep) != stack.end()) return true;
            if (visited.find(dep) == visited.end()) {
                if (dfs_cycle(dep, visited, stack)) return true;
            }
        }
    }
    stack.erase(name);
    return false;
}

std::vector<std::string> DependencyGraph::topological_sort() const {
    std::unordered_map<std::string, int> remaining_deps;
    std::unordered_map<std::string, std::vector<std::string>> dependents;

    for (const auto &kv : nodes_) {
        remaining_deps[kv.first] = static_cast<int>(kv.second.dependencies.size());
    }
    for (const auto &kv : nodes_) {
        for (const auto &dep : kv.second.dependencies) {
            dependents[dep].push_back(kv.first);
        }
    }

    std::queue<std::string> ready;
    for (const auto &kv : remaining_deps) {
        if (kv.second == 0) ready.push(kv.first);
    }

    std::vector<std::string> result;
    result.reserve(nodes_.size());
    while (!ready.empty()) {
        std::string node = ready.front();
        ready.pop();
        result.push_back(node);

        auto it = dependents.find(node);
        if (it == dependents.end()) continue;
        for (const auto &dependent : it->second) {
            auto jt = remaining_deps.find(dependent);
            if (jt == remaining_deps.end()) continue;
            if (--jt->second == 0) {
                ready.push(dependent);
            }
        }
    }

    return result;
}

std::vector<std::string> DependencyGraph::ready_nodes() const {
    std::vector<std::string> ready;
    for (const auto &kv : nodes_) {
        bool all_deps_ready = true;
        for (const auto &dep : kv.second.dependencies) {
            auto it = nodes_.find(dep);
            if (it != nodes_.end() && !it->second.visited) {
                all_deps_ready = false;
                break;
            }
        }
        if (all_deps_ready && !kv.second.visited) {
            ready.push_back(kv.first);
        }
    }
    return ready;
}

} // namespace dombuild
