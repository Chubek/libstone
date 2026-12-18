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
            auto it = rules.find(n.kind);
            if (it == rules.end())
                return result;
            if (!fuel)
                throw std::length_error("extension limit exceeded");
            --fuel;
            return self(self, it->second(std::move(result)), depth + 1);
        };
        return walk(walk, root, 0);
    }
};
} // namespace firestone::front
