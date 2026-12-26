#pragma once
#include "Core.hpp"
namespace Firestone::proof {
class DependencyGraph {
    std::map<std::string,std::set<std::string>> edges_;
public:
    void add(std::string name, std::set<std::string> imports) {
        check_name(name);
        require(!edges_.count(name), "duplicate dependency graph node");
        for (const auto& dep : imports) require(edges_.count(dep) != 0, "missing or cyclic dependency");
        edges_.emplace(std::move(name), std::move(imports)); // imports must already be topologically admitted
    }
    std::vector<std::string> order(const std::string& root, Limits limits = {}) const {
        Budget b(limits); std::vector<std::string> out;
        std::set<std::string> seen;
        const auto visit = [&](auto&& self, const std::string& name, std::size_t depth) -> void {
            b.tick(); b.depth(depth);
            auto it = edges_.find(name); require(it != edges_.end(), "missing dependency");
            if (!seen.insert(name).second) return;
            for (const auto& dependency : it->second) self(self, dependency, depth+1);
            out.push_back(name);
        };
        visit(visit, root, 1); return out;
    }
};
}
