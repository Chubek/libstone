#pragma once
#include "Common.hpp"

namespace firestone::front {
// Describe a foreign node without children; enumerate its children in source order.
template <class T, class Describe, class Children>
Node adapt(const T &root, Describe describe, Children children, Limits limits = {}) {
    detail::Budget b{limits};
    auto walk = [&](auto &self, const T &t, Id depth) -> Node {
        b.visit(depth);
        Node result = describe(t);
        for (auto &c : children(t))
            result.children.push_back(self(self, c, depth + 1));
        return result;
    };
    return walk(walk, root, 0);
}
} // namespace firestone::front
