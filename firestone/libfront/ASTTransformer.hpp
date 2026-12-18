#pragma once
#include "Common.hpp"

namespace firestone::front {
inline Node transform(const Node &root, const Rewrite &rewrite, Limits limits = {}) {
    detail::Budget b{limits};
    auto walk = [&](auto &self, const Node &n, Id depth) -> Node {
        b.visit(depth);
        Node result{n.kind, n.text, {}, n.span, n.tags};
        for (auto &c : n.children)
            result.children.push_back(self(self, c, depth + 1));
        return rewrite(std::move(result));
    };
    return walk(walk, root, 0);
}
} // namespace firestone::front
