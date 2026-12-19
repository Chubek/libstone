#pragma once
#include "Binder.hpp"

namespace firestone::front {
// Value -> potential sources, including aliases and heap contents.
// Assignment edges deliberately merge all writes to a binding.
inline Graph heap_graph(const Program &p) {
    Graph g;
    for (Id i = 0; i < p.nodes.size(); ++i) {
        auto &n = p[i];
        auto &k = n.kind;
        auto &c = n.children;
        if (k == "name" && n.target != none)
            g[i].insert(n.target);
        if (k == "assign" && n.target != none)
            g[n.target].insert(c.at(0));
        if (k == "let" || k == "move" || k == "box" || k == "load" || k == "borrow" || k == "return")
            g[i].insert(c.at(0));
        if (k == "if" && c.size() == 3)
            g[i].insert(c.begin() + 1, c.end());
        if ((k == "block" || k == "seq" || k == "fn") && !c.empty() && p[c.back()].kind != "let" &&
            p[c.back()].kind != "fn")
            g[i].insert(c.back());
        if (k == "return" && n.owner != none)
            g[n.owner].insert(i);
        if (k == "call" && n.target != none && p[n.target].kind == "fn") {
            g[i].insert(n.target);
            auto &formals = p[n.target].children;
            for (Id j = 0; j < c.size() && j < formals.size() && p[formals[j]].kind == "param"; ++j)
                g[formals[j]].insert(c[j]);
        }
    }
    return g;
}
} // namespace firestone::front
