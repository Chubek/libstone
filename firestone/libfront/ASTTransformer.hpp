#pragma once
#include "Common.hpp"

namespace firestone::front {
inline Node transform(const Node &root, const Rewrite &rewrite, Limits limits = {}) {
    detail::Budget b{limits};
    struct Frame {
        const Node *input;
        Id next;
        Node output;
    };
    auto make_frame = [](const Node &n) -> Frame {
        return {&n, 0, {n.kind, n.text, {}, n.span, n.tags}};
    };
    b.visit(0);
    std::vector<Frame> stack;
    stack.push_back(make_frame(root));
    while (true) {
        auto &frame = stack.back();
        if (frame.next < frame.input->children.size()) {
            const Node &child = frame.input->children[frame.next++];
            b.visit(stack.size());
            stack.push_back(make_frame(child));
            continue;
        }
        Node result = rewrite(std::move(frame.output));
        stack.pop_back();
        if (stack.empty())
            return result;
        stack.back().output.children.push_back(std::move(result));
    }
}
} // namespace firestone::front
