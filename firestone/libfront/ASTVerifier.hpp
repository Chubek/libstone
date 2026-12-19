#pragma once
#include "ASTContract.hpp"
#include "VisitorTemplate.hpp"

namespace firestone::front {
inline Diagnostics verify_ast(const Node &root, const Contract &contract = core_contract(),
                              Limits limits = {}) {
    Diagnostics errors;
    detail::Budget budget{limits};
    struct Frame {
        const Node *node;
        Id next;
    };
    std::vector<Frame> stack;
    auto enter = [&](const Node &n, Id depth) {
        budget.visit(depth);
        auto fail = [&](std::string msg) { errors.push_back({n.span, std::move(msg)}); };
        if (n.span.begin > n.span.end)
            fail("reversed span");
        auto it = contract.find(n.kind);
        if (it == contract.end())
            fail("unknown node: " + n.kind);
        else {
            const auto &rule = it->second;
            if (rule.named && n.text.empty())
                fail("missing text: " + n.kind);
            if (n.children.size() < rule.min || n.children.size() > rule.max)
                fail("bad arity: " + n.kind);
            else if (rule.check) {
                auto msg = rule.check(n);
                if (!msg.empty())
                    fail(msg);
            }
        }
        stack.push_back({&n, 0});
    };
    enter(root, 0);
    while (!stack.empty()) {
        auto &frame = stack.back();
        if (frame.next == frame.node->children.size()) {
            stack.pop_back();
        } else {
            const Node &child = frame.node->children[frame.next++];
            enter(child, stack.size());
        }
    }
    return errors;
}
} // namespace firestone::front
