#pragma once
#include "Common.hpp"

namespace firestone::front {
// Preorder; returning false prunes this subtree.
template <class Visitor> void visit(const Node &root, Visitor &&visitor, Limits limits = {}) {
    detail::Budget b{limits};
    struct Frame { const Node *node; Id next; };
    b.visit(0);
    if (!visitor(root))
        return;
    std::vector<Frame> stack{{&root, 0}};
    while (!stack.empty()) {
        auto &frame = stack.back();
        if (frame.next == frame.node->children.size()) {
            stack.pop_back();
            continue;
        }
        const Node &child = frame.node->children[frame.next++];
        b.visit(stack.size());
        if (visitor(child))
            stack.push_back({&child, 0});
    }
}
} // namespace firestone::front
