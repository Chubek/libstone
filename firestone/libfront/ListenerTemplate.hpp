#pragma once
#include "Common.hpp"

namespace firestone::front {
template <class Listener> void listen(const Node &root, Listener &listener, Limits limits = {}) {
    detail::Budget b{limits};
    auto walk = [&](auto &self, const Node &n, Id depth) -> void {
        b.visit(depth);
        listener.enter(n);
        for (auto &c : n.children)
            self(self, c, depth + 1);
        listener.leave(n);
    };
    walk(walk, root, 0);
}
} // namespace firestone::front
