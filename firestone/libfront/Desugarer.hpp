#pragma once
#include "ASTExtender.hpp"

namespace firestone::front {
inline Node desugar(const Node &root) {
    ASTExtender rules;
    rules.define("unless", [](Node n) {
        if (n.children.size() != 2)
            throw std::invalid_argument("unless needs condition and body");
        n.kind = "if";
        n.children[0] = Node{"not", "", {std::move(n.children[0])}, n.span};
        return n;
    });
    rules.define("neg", [](Node n) {
        if (n.children.size() != 1)
            throw std::invalid_argument("neg needs an operand");
        n.kind = "sub";
        n.children.insert(n.children.begin(), Node{"int", "0", {}, n.span});
        return n;
    });
    return rules.expand(root);
}
} // namespace firestone::front
