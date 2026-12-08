#ifndef FIRESTONE_LIBSYNTH_DECISION_TREE_HPP
#define FIRESTONE_LIBSYNTH_DECISION_TREE_HPP
#include "Common.hpp"
#include <numeric>

namespace libstone::firestone::synth {

struct TreeBudget {
    std::size_t max_splits_on_path = 6;
    std::size_t max_work = 100000;
};

// Learn a bounded ITE tree from caller-supplied Boolean tests and typed leaves.
// Predicate/leaf evaluation must be defined only on rows that reach that node.
// No statistical generalization or minimum global tree size is implied.
inline SearchResult learn_decision_tree(const Signature& sig, Sort output,
                                        std::span<const Example> rows, std::span<const Term> predicates,
                                        std::span<const Term> leaves, TreeBudget budget = {}) {
    if (!valid_sort(output) || !std::all_of(sig.begin(), sig.end(), valid_sort) ||
        budget.max_splits_on_path > 16)
        throw std::invalid_argument("invalid decision tree specification");
    if (rows.empty()) throw std::invalid_argument("decision tree requires training rows");
    for (const auto& e : rows)
        if (!conforms(e.inputs, sig) || sort_of(e.output) != output)
            throw std::invalid_argument("invalid training row");
    for (const auto& p : predicates)
        if (!p || p->sort() != Sort::Bool || !well_typed(p, sig))
            throw std::invalid_argument("invalid decision predicate");
    for (const auto& l : leaves)
        if (!l || l->sort() != output || !well_typed(l, sig))
            throw std::invalid_argument("invalid decision leaf");
    SearchResult report;
    bool limited = false;
    auto tick = [&]() {
        if (report.work == budget.max_work) { limited = true; return false; }
        ++report.work;
        return true;
    };
    using Rows = std::vector<std::size_t>;
    auto build = [&](auto&& recurse, const Rows& active, std::size_t depth,
                     std::size_t nodes, std::size_t height) -> Term {
        if (!tick() || !nodes || !height) return {};
        for (const auto& l : leaves) {
            if (!tick()) return {};
            if (l->size() > nodes || l->depth() > height) continue;
            bool ok = true;
            for (auto i : active) {
                if (!tick()) return {};
                if (!agrees(l, rows[i])) { ok = false; break; }
            }
            if (ok) return l;
        }
        if (!depth || height < 2) return {};
        for (const auto& p : predicates) {
            if (!tick()) return {};
            if (p->size() + 3 > nodes || p->depth() >= height) continue;
            Rows yes, no;
            bool defined = true;
            for (auto i : active) {
                if (!tick()) return {};
                auto v = evaluate(p, rows[i].inputs);
                if (!v) { defined = false; break; }
                (std::get<bool>(*v) ? yes : no).push_back(i);
            }
            if (!defined || yes.empty() || no.empty()) continue;
            const auto children = nodes - 1 - p->size();
            auto left = recurse(recurse, yes, depth - 1, children - 1, height - 1);
            if (limited) return {};
            if (!left) continue;
            auto right = recurse(recurse, no, depth - 1, children - left->size(), height - 1);
            if (limited) return {};
            if (right) return Expr::apply(Op::Ite, {p, left, right});
            // Alternative smaller left subtrees can fit a constrained right subtree.
            for (auto cap = left->size() - 1; cap && !limited; cap = left->size() - 1) {
                left = recurse(recurse, yes, depth - 1, cap, height - 1);
                if (!left || limited) break;
                right = recurse(recurse, no, depth - 1, children - left->size(), height - 1);
                if (right) return Expr::apply(Op::Ite, {p, left, right});
            }
            if (limited) return {};
        }
        return {};
    };
    Rows active(rows.size());
    std::iota(active.begin(), active.end(), std::size_t{0});
    for (std::size_t depth = 0; depth <= budget.max_splits_on_path && !limited; ++depth)
        if ((report.term = build(build, active, depth, Expr::max_nodes, Expr::max_depth))) break;
    report.status = report.term ? SearchStatus::Found : limited ? SearchStatus::Limit : SearchStatus::Exhausted;
    return report;
}

} // namespace libstone::firestone::synth
#endif
