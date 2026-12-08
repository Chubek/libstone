#ifndef FIRESTONE_LIBSYNTH_PROGRAM_REPAIR_HPP
#define FIRESTONE_LIBSYNTH_PROGRAM_REPAIR_HPP
#include "InductiveSynth.hpp"
#include <tuple>

namespace libstone::firestone::synth {

using TermPath = std::vector<std::size_t>;
struct RepairSite { TermPath path; HoleId replacements; };
struct RepairResult {
    SearchStatus status = SearchStatus::Exhausted;
    Term term; // Under Limit, a non-null term is a valid but not necessarily best repair.
    std::optional<TermPath> edited; // Empty path denotes the root; nullopt means unchanged.
    std::size_t cost = 0;
    std::size_t work = 0;
};

namespace detail {
inline Term subtree(const Term& root, std::span<const std::size_t> path) {
    Term term = root;
    for (auto k : path) {
        if (k >= term->args().size()) throw std::invalid_argument("repair path goes outside the term");
        term = term->args()[k];
    }
    return term;
}
inline Term replace_subtree(const Term& t, std::span<const std::size_t> path, const Term& replacement) {
    if (path.empty()) return replacement;
    auto args = t->args();
    args[path.front()] = replace_subtree(args[path.front()], path.subspan(1), replacement);
    return Expr::apply(t->op(), std::move(args));
}
inline std::size_t repair_cost(const Term& a, const Term& b) {
    if (a == b) return 0;
    if (a->op() != b->op() || a->sort() != b->sort()) return std::max(a->size(), b->size());
    if (a->op() == Op::Constant) return a->value() != b->value();
    if (a->op() == Op::Input) return a->input_index() != b->input_index();
    std::size_t sum = 0;
    for (std::size_t i = 0; i < a->args().size(); ++i) sum += repair_cost(a->args()[i], b->args()[i]);
    return sum;
}
} // namespace detail

// Search single-site substitutions. Ranking: structural edit cost, total result
// size, then caller site and grammar enumeration order. The shared budget is
// charged across sites; tests should include both failures and regressions.
inline RepairResult repair_program(const Grammar& g, const Term& original,
                                   std::span<const RepairSite> sites,
                                   std::span<const Example> tests, SearchBudget budget = {},
                                   Strategy strategy = Strategy::BottomUp) {
    detail::validate_budget(budget);
    detail::validate_strategy(strategy);
    if (!original || !well_typed(original, g.signature()) || tests.empty())
        throw std::invalid_argument("repair needs a typed original and tests");
    for (const auto& test : tests)
        if (!conforms(test.inputs, g.signature()) || sort_of(test.output) != original->sort())
            throw std::invalid_argument("invalid repair test");
    for (const auto& site : sites)
        if (detail::subtree(original, site.path)->sort() != g.hole(site.replacements).sort)
            throw std::invalid_argument("repair site sort mismatch");
    if (agrees_all(original, tests)) return {SearchStatus::Found, original, {}, 0, 0};

    RepairResult out;
    for (const auto& site : sites) {
        const auto old = detail::subtree(original, site.path);
        const auto patch = enumerate_candidates(g, site.replacements, budget, strategy, [&](const Term& repl) {
            const auto cost = detail::repair_cost(old, repl);
            const auto size = original->size() - old->size() + repl->size();
            if (!cost || size > Expr::max_nodes || site.path.size() + repl->depth() > Expr::max_depth ||
                (out.term && std::tuple{cost, size} >= std::tuple{out.cost, out.term->size()}))
                return false;
            auto modified = detail::replace_subtree(original, site.path, repl);
            if (agrees_all(modified, tests)) {
                out.term = std::move(modified); out.edited = site.path; out.cost = cost;
            }
            return false;
        });
        out.work += patch.work;
        budget.max_work -= patch.work;
        budget.max_terms -= patch.retained;
        if (patch.status == SearchStatus::Limit) { out.status = SearchStatus::Limit; return out; }
    }
    if (out.term) out.status = SearchStatus::Found;
    return out;
}
} // namespace libstone::firestone::synth
#endif
