#pragma once
#include "ASTTransformer.hpp"

namespace firestone::front {
// Only sequence nodes are associative. Blocks introduce scopes.
inline Node normalize(const Node &root) {
    return transform(root, [](Node n) {
        if (n.kind == "seq") {
            std::vector<Node> flat;
            for (auto &c : n.children) {
                if (c.kind == "seq" && c.tags.empty()) {
                    for (auto &part : c.children)
                        flat.push_back(std::move(part));
                } else
                    flat.push_back(std::move(c));
            }
            n.children = std::move(flat);
        }
        return n;
    });
}
} // namespace firestone::front
