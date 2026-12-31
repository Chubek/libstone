#ifndef MLVM_EXTCC_DEPENDENCY_GRAPH_HPP
#define MLVM_EXTCC_DEPENDENCY_GRAPH_HPP

#include "../ffi/service_records.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace mlvm::ilkern::detail::records {

// Edges are dependency -> dependent. Layers contain all nodes ready in the
// same round, in declaration order. The residual is blocked by a cycle;
// it can include downstream nodes that are not themselves on a cycle.
struct DependencyGraph {
    std::vector<std::string_view> names;
    std::vector<Node> declarations;
    std::map<std::string_view, size_t> index;
    std::vector<std::set<size_t>> successors;
    std::vector<std::vector<size_t>> layers;
    std::vector<size_t> blocked;

    DependencyGraph(Node input, std::string_view list_key,
                    std::string_view dependency_key = "depends_on")
    {
        for (auto entry : sequence(get(input, list_key), list_key)) {
            const auto id = records::name(get(entry, "id"), "id");
            if (!index.emplace(id, names.size()).second)
                throw std::invalid_argument("duplicate dependency node: " + std::string(id));
            names.push_back(id);
            declarations.push_back(entry);
        }
        successors.resize(names.size());
        std::vector<size_t> indegree(names.size());
        size_t edge_count = 0;
        for (size_t position = 0; position < names.size(); ++position) {
            if (const auto *dependencies = get(declarations[position], dependency_key)) {
                for (auto entry : sequence(dependencies, dependency_key)) {
                    const auto dependency = lookup(records::name(entry, dependency_key));
                    if (successors[dependency].insert(position).second) {
                        if (++edge_count > 65536)
                            throw std::invalid_argument("dependency graph exceeds the supported edge count");
                        ++indegree[position];
                    }
                }
            }
        }
        std::vector<size_t> ready;
        for (size_t position = 0; position < names.size(); ++position)
            if (!indegree[position])
                ready.push_back(position);
        while (!ready.empty()) {
            layers.push_back(std::move(ready));
            ready.clear();
            for (auto position : layers.back())
                for (auto dependent : successors[position])
                    if (--indegree[dependent] == 0)
                        ready.push_back(dependent);
            std::sort(ready.begin(), ready.end());
        }
        for (size_t position = 0; position < names.size(); ++position)
            if (indegree[position])
                blocked.push_back(position);
    }

    size_t lookup(std::string_view id) const
    {
        const auto found = index.find(id);
        if (found == index.end())
            throw std::invalid_argument("unknown dependency node: " + std::string(id));
        return found->second;
    }

    void require_acyclic() const
    {
        if (!blocked.empty())
            throw std::invalid_argument("dependency graph contains a cycle");
    }

    Value ids(const std::vector<size_t> &positions) const
    {
        auto result = array();
        for (auto position : positions)
            push(result.get(), string(names[position]));
        return result;
    }

    Value order() const
    {
        require_acyclic();
        auto result = array();
        for (const auto &layer : layers)
            for (auto position : layer)
                push(result.get(), string(names[position]));
        return result;
    }

    Value ready_sets() const
    {
        require_acyclic();
        auto result = array();
        for (const auto &layer : layers)
            push(result.get(), ids(layer));
        return result;
    }

    Value graph() const
    {
        auto result = object();
        auto nodes = array();
        auto edges = array();
        for (size_t position = 0; position < names.size(); ++position) {
            push(nodes.get(), clone(declarations[position]));
            for (auto dependent : successors[position]) {
                auto edge = array();
                push(edge.get(), string(names[position]));
                push(edge.get(), string(names[dependent]));
                push(edges.get(), std::move(edge));
            }
        }
        put(result.get(), "nodes", std::move(nodes));
        put(result.get(), "edges", std::move(edges));
        return result;
    }
};

} // namespace mlvm::ilkern::detail::records

#endif
