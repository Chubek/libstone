#pragma once
#include "VisitorTemplate.hpp"

namespace firestone::front {
using Imports = std::map<std::string, std::set<std::string>>;
inline Imports imports(const std::vector<Node> &modules) {
    Imports graph;
    for (auto &m : modules) {
        if (m.kind != "module" || m.text.empty() || !graph.emplace(m.text, std::set<std::string>{}).second)
            throw std::invalid_argument("expected unique modules");
        visit(m, [&](const Node &n) {
            if (n.kind == "import" && n.text.empty())
                throw std::invalid_argument("empty import name");
            if (n.kind == "import")
                graph[m.text].insert(n.text);
            return true;
        });
    }
    return graph;
}
// Dependencies precede importers. External dependencies must be supplied explicitly.
inline std::vector<std::string> import_order(const Imports &graph) {
    std::map<std::string, Id> pending;
    Imports clients;
    std::set<std::string> ready;
    for (auto &item : graph) {
        pending[item.first] = item.second.size();
        if (item.second.empty())
            ready.insert(item.first);
        for (auto &dep : item.second) {
            if (!graph.count(dep))
                throw std::invalid_argument("missing module: " + dep);
            clients[dep].insert(item.first);
        }
    }
    std::vector<std::string> order;
    while (!ready.empty()) {
        auto name = *ready.begin();
        ready.erase(ready.begin());
        order.push_back(name);
        for (auto &client : clients[name])
            if (--pending[client] == 0)
                ready.insert(client);
    }
    if (order.size() != graph.size())
        throw std::invalid_argument("import cycle");
    return order;
}
} // namespace firestone::front
