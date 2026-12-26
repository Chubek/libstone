#pragma once
#include "Theory.hpp"
#include "DependencyGraph.hpp"
namespace Firestone::proof {
// Named, immutable theory snapshots. An import is an explicit signature extension;
// importing a theorem still requires replay against the destination snapshot.
class TheoryEnvironment {
    struct Entry { Theory theory; std::set<std::string> imports; };
    std::map<std::string,Entry> entries_;
    DependencyGraph graph_;
public:
    void publish(std::string name, Theory theory, std::set<std::string> imports = {}) {
        check_name(name); require(!entries_.count(name), "duplicate theory");
        for (const auto& dep : imports) {
            const auto& source = get(dep);
            require(source.logic() == theory.logic(), "different logic foundations");
            for (const auto& sort : source.sorts()) require(theory.sorts().count(sort) != 0, "missing imported sort");
            for (const auto& pair : source.constants()) {
                auto i = theory.constants().find(pair.first);
                require(i != theory.constants().end() && i->second == pair.second, "incompatible imported signature");
                const auto old = source.definitions().find(pair.first), now = theory.definitions().find(pair.first);
                require((old == source.definitions().end()) == (now == theory.definitions().end()), "import changes constant definition");
                if (old != source.definitions().end()) require(old->second == now->second, "incompatible definition");
            }
            for (const auto& pair : source.axioms()) {
                auto i = theory.axioms().find(pair.first);
                require(i != theory.axioms().end() && i->second == pair.second, "incompatible imported axiom");
            }
        }
        auto graph = graph_; graph.add(name, imports);
        entries_.emplace(name, Entry{std::move(theory), std::move(imports)}); graph_ = std::move(graph);
    }
    const Theory& get(const std::string& name) const {
        auto i = entries_.find(name); require(i != entries_.end(), "unknown theory"); return i->second.theory;
    }
    std::vector<std::string> dependencies(const std::string& name, Limits limits = {}) const {
        return graph_.order(name,limits);
    }
};
}
