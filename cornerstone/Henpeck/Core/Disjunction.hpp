#pragma once
#include <libproof/LibProof.hpp>

namespace henpeck {
namespace lp = Firestone::proof;

// Constructive elimination of an assumed A ∨ B. Keeps the original context
// in each branch, and restores it after OrElim discharges branch assumptions.
class DisjunctionCases {
    lp::Judgment goal_;
    lp::Term source_;

    static lp::Judgment checked_goal(const lp::Judgment& goal, const lp::Term& source,
                                     lp::Budget& budget) {
        lp::require(source.op() == lp::Op::Or, "cases requires a disjunction");
        lp::require(goal.assumptions.count(source) != 0, "cases requires an assumed disjunction");
        lp::bounded(goal.assumptions.size() <= budget.limits().nodes, "cases context limit");
        budget.tick(goal.assumptions.size());
        return goal;
    }

public:
    DisjunctionCases(const lp::Judgment& goal, const lp::Term& source, lp::Budget& budget)
        : goal_(checked_goal(goal, source, budget)), source_(source) {}

    const lp::Term& hypothesis(bool left) const { return source_.args()[left ? 0 : 1]; }

    lp::Judgment branch(bool left, lp::Budget& budget) const {
        const auto& assumption = hypothesis(left);
        lp::bounded(goal_.assumptions.size() < budget.limits().nodes ||
                    goal_.assumptions.count(assumption) != 0, "cases context limit");
        budget.tick(goal_.assumptions.size());
        auto result = goal_;
        result.assumptions.insert(assumption);
        return result;
    }

    // Emit candidate DAG nodes. The caller must replay the full exact judgment.
    template<class Emit>
    lp::ProofId discharge(lp::ProofId left, lp::ProofId right, lp::Budget& budget, Emit emit) const {
        budget.tick(goal_.assumptions.size());
        auto assumption = emit({lp::Rule::Assume, {}, {source_}});
        auto result = emit({lp::Rule::OrElim, {assumption, left, right}});
        return emit({lp::Rule::Weaken, {result},
                     std::vector<lp::Term>(goal_.assumptions.begin(), goal_.assumptions.end())});
    }
};
}
