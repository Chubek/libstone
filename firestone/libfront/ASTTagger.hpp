#pragma once
#include "ASTTransformer.hpp"

namespace firestone::front {
inline Node tag(const Node &root, const std::function<Tags(const Node &)> &annotations, Limits limits = {}) {
    return transform(root, [&](Node n) {
        for (auto &pair : annotations(n))
            n.tags.insert_or_assign(pair.first, pair.second);
        return n;
    }, limits);
}
} // namespace firestone::front
