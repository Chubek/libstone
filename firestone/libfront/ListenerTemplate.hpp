#pragma once
#include "Common.hpp"

namespace firestone::front {
template <class Listener> void listen(const Node &root, Listener &listener, Limits limits = {}) {
    detail::Budget b{limits};
    struct Frame { const Node *node; Id next; };
    b.visit(0);
    listener.enter(root);
    std::vector<Frame> stack{{&root, 0}};
    while (!stack.empty()) {
        auto &frame = stack.back();
        if (frame.next == frame.node->children.size()) {
            listener.leave(*frame.node);
            stack.pop_back();
            continue;
        }
        const Node &child = frame.node->children[frame.next++];
        b.visit(stack.size());
        listener.enter(child);
        stack.push_back({&child, 0});
    }
}
} // namespace firestone::front
