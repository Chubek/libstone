#pragma once
#include "ASTTransformer.hpp"

namespace firestone::front {
inline Node disambiguate(const Node &root, const std::function<int(const Node &)> &rank) {
    return transform(root, [&](Node n) {
        if (n.kind != "choice")
            return n;
        Id best = none;
        int score = 0;
        bool tie = false;
        for (Id i = 0; i < n.children.size(); ++i) {
            int s = rank(n.children[i]);
            if (best == none || s > score) {
                best = i;
                score = s;
                tie = false;
            } else if (s == score)
                tie = true;
        }
        if (best == none || tie)
            throw std::invalid_argument("no unique alternative");
        return std::move(n.children[best]);
    });
}
} // namespace firestone::front
