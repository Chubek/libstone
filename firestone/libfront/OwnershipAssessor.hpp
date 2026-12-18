#pragma once
#include "Binder.hpp"

namespace firestone::front {
// Track possibly moved declarations. Reinitialization clears the state.
// Analyze sibling branches independently, joining by union.
inline Diagnostics check_moves(const Program &p) {
    Diagnostics errors;
    using State = std::set<Id>;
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
            auto local = moved;
            for (Id j : c)
                self(self, j, local);
            return;
        }
        for (Id j : c)
            self(self, j, moved);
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
