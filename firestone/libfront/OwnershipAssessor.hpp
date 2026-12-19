#pragma once
#include "CallgraphBuilder.hpp"

namespace firestone::front {
// Track possibly moved declarations. Reinitialization clears the state.
// Analyze sibling branches independently, joining by union.
inline Diagnostics check_moves(const Program &p) {
    Diagnostics errors;
    using State = std::set<Id>;
    // Include captures needed by transitively called functions, including
    // recursive call cycles. Only declarations in the current state matter at
    // a particular call site.
    Graph required;
    for (const auto &n : p.nodes)
        if (n.kind == "name" && n.owner != none && n.target != none &&
            p[n.target].owner != n.owner)
            required[n.owner].insert(n.target);
    auto calls = callgraph(p);
    bool changed;
    do {
        changed = false;
        for (const auto &edge : calls)
            for (Id callee : edge.second) {
                auto &dst = required[edge.first];
                auto &src = required[callee];
                auto before = dst.size();
                dst.insert(src.begin(), src.end());
                changed |= dst.size() != before;
            }
    } while (changed);
    auto walk = [&](auto &self, Id id, State &moved) -> void {
        auto &n = p[id];
        auto &c = n.children;
        if (n.kind == "if") {
            self(self, c.at(0), moved);
            auto other = moved;
            self(self, c.at(1), moved);
            if (c.size() == 3)
                self(self, c[2], other);
            moved.insert(other.begin(), other.end());
            return;
        }
        if (n.kind == "fn") {
            // Declarations are hoisted; their bodies do not execute at the
            // position where the declaration appears in the enclosing block.
            State local;
            for (Id j : c)
                self(self, j, local);
            return;
        }
        for (Id j : c)
            self(self, j, moved);
        if (n.kind == "call" && n.target != none) {
            for (Id capture : required[n.target])
                if (moved.count(capture))
                    errors.push_back({n.span, "use after move: " + p[capture].text});
        }
        if (n.kind == "name" && moved.count(n.target))
            errors.push_back({n.span, "use after move: " + n.text});
        if (n.kind == "move") {
            auto &source = p[c.at(0)];
            if (source.kind != "name")
                errors.push_back({n.span, "move requires a name"});
            else if (source.target != none)
                moved.insert(source.target);
        }
        if (n.kind == "assign")
            moved.erase(n.target);
    };
    State state;
    if (!p.nodes.empty())
        walk(walk, 0, state);
    return errors;
}
} // namespace firestone::front
