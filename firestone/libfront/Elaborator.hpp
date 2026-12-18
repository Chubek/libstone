#pragma once
#include "ASTTransformer.hpp"
#include "ConstraintGenerator.hpp"

namespace firestone::front {
struct Elaboration {
    TypeEnv types;
    Diagnostics errors;
};
inline Elaboration infer(const Program &p) {
    auto input = generate(p);
    auto result = solve(input.constraints);
    input.errors.insert(input.errors.end(), result.errors.begin(), result.errors.end());
    for (auto &ty : input.types)
        ty = substitute(ty, result.bindings);
    return {std::move(input.types), std::move(input.errors)};
}
inline Node elaborate(const Node &root, const TypeEnv &types) {
    Id i = 0;
    auto walk = [&](auto &self, const Node &n) -> Node {
        Node result{n.kind, n.text, {}, n.span, n.tags};
        result.tags["inferred"] = types.at(i++).str();
        for (auto &c : n.children)
            result.children.push_back(self(self, c));
        return result;
    };
    auto tree = walk(walk, root);
    if (i != types.size())
        throw std::invalid_argument("type count mismatch");
    return tree;
}
} // namespace firestone::front
