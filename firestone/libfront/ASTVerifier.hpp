#pragma once
#include "ASTContract.hpp"
#include "VisitorTemplate.hpp"

namespace firestone::front {
inline Diagnostics verify_ast(const Node &root, const Contract &contract = core_contract(),
                              Limits limits = {}) {
    Diagnostics errors;
    visit(
        root,
        [&](const Node &n) {
            auto fail = [&](std::string msg) { errors.push_back({n.span, std::move(msg)}); };
            if (n.span.begin > n.span.end)
                fail("reversed span");
            auto it = contract.find(n.kind);
            if (it == contract.end())
                fail("unknown node: " + n.kind);
            else {
                auto &rule = it->second;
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
            return true;
        },
        limits);
    return errors;
}
} // namespace firestone::front
