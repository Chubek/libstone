#pragma once
#include "VisitorTemplate.hpp"

namespace firestone::front {
inline std::string serialize(const Node &root, Limits limits = {}) {
    std::string out = "LF1:";
    auto number = [&](Id v) { out += std::to_string(v) + ":"; };
    auto field = [&](const std::string &value) {
        number(value.size());
        out += value;
    };
    struct Frame {
        const Node *node;
        Id next;
    };
    detail::Budget budget{limits};
    std::vector<Frame> stack;
    const Node *current = &root;
    while (current) {
        budget.visit(stack.size());
        const Node &n = *current;
        if (n.kind.empty() || n.span.end < n.span.begin)
            throw std::invalid_argument("invalid AST");
        field(n.kind);
        field(n.text);
        field(n.span.file);
        number(n.span.begin);
        number(n.span.end);
        number(n.tags.size());
        for (const auto &t : n.tags) {
            field(t.first);
            field(t.second);
        }
        number(n.children.size());
        if (!n.children.empty())
            stack.push_back({&n, 0});
        current = nullptr;
        while (!stack.empty()) {
            auto &frame = stack.back();
            if (frame.next == frame.node->children.size()) {
                stack.pop_back();
            } else {
                current = &frame.node->children[frame.next++];
                break;
            }
        }
    }
    return out;
}
} // namespace firestone::front
