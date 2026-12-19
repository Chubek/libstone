#pragma once
#include "ASTTransformer.hpp"

namespace firestone::front {
class ASTExtender {
    std::map<std::string, Rewrite> rules;

public:
    void define(std::string kind, Rewrite rule) {
        if (kind.empty() || !rule || !rules.emplace(kind, std::move(rule)).second)
            throw std::invalid_argument("invalid or duplicate extension");
    }
    Node expand(const Node &root, Id fuel = 1024, Limits limits = {}) const {
        detail::Budget b{limits};
        auto walk = [&](auto &self, const Node &n, Id depth) -> Node {
            b.visit(depth);
            Node result{n.kind, n.text, {}, n.span, n.tags};
            for (auto &c : n.children)
                result.children.push_back(self(self, c, depth + 1));
            while (true) {
                auto it = rules.find(result.kind);
                if (it == rules.end())
                    return result;
                if (!fuel)
                    throw std::length_error("extension limit exceeded");
                --fuel;
                Node rewritten = it->second(std::move(result));
                // A replacement occupies the same position in the tree.
                // Count its visit but do not increase its structural depth.
                b.visit(depth);
                result = Node{rewritten.kind, rewritten.text, {}, rewritten.span, rewritten.tags};
                for (auto &c : rewritten.children)
                    result.children.push_back(self(self, c, depth + 1));
            }
        };
        return walk(walk, root, 0);
    }
};
} // namespace firestone::front
