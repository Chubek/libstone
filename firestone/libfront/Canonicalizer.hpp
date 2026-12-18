#pragma once
#include "ASTTransformer.hpp"

namespace firestone::front {
inline Node canonicalize(const Node &root, const std::map<std::string, std::string> &aliases) {
    return transform(root, [&](Node n) {
        std::set<std::string> seen;
        while (aliases.count(n.kind)) {
            if (!seen.insert(n.kind).second)
                throw std::invalid_argument("cyclic kind alias");
            n.kind = aliases.at(n.kind);
            if (n.kind.empty())
                throw std::invalid_argument("empty kind alias");
        }
        return n;
    });
}
} // namespace firestone::front
