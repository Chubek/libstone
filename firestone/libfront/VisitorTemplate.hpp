#pragma once
#include "Common.hpp"

namespace firestone::front {
// Preorder; returning false prunes this subtree.
template <class Visitor> void visit(const Node &root, Visitor &&visitor, Limits limits = {}) {
    detail::Budget b{limits};
    auto walk = [&](auto &self, const Node &n, Id depth) -> void {
        b.visit(depth);
        if (visitor(n))
            for (auto &c : n.children)
                self(self, c, depth + 1);
    };
    walk(walk, root, 0);
}
} // namespace firestone::front
