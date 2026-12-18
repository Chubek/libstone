#pragma once
#include "ConstraintSolver.hpp"

namespace firestone::front {
struct Signature {
    std::string name;
    std::vector<Type> params;
    Type result;
};
struct Match {
    Id index;
    Type result;
};
inline Match resolve_overload(const std::vector<Signature> &choices, const std::string &name,
                              const std::vector<Type> &args) {
    Match best{none, {}};
    Id cost = none;
    bool tie = false;
    for (Id i = 0; i < choices.size(); ++i) {
        auto &sig = choices[i];
        if (sig.name != name || sig.params.size() != args.size())
            continue;
        std::vector<Constraint> equations;
        Id score = 0;
        for (Id j = 0; j < args.size(); ++j) {
            equations.push_back({sig.params[j], args[j]});
            if (!(args[j] == sig.params[j]))
                ++score;
        }
        auto solution = solve(equations);
        if (!solution.errors.empty())
            continue;
        if (score < cost) {
            best = {i, substitute(sig.result, solution.bindings)};
            cost = score;
            tie = false;
        } else if (score == cost)
            tie = true;
    }
    if (best.index == none || tie)
        throw std::invalid_argument((tie ? "ambiguous overload: " : "no overload: ") + name);
    return best;
}
} // namespace firestone::front
