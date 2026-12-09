#ifndef FIRESTONE_LIBSYNTH_TYPE_DIRECTED_SYNTHESIS_HPP
#define FIRESTONE_LIBSYNTH_TYPE_DIRECTED_SYNTHESIS_HPP
#include "BottomUpEnumeration.hpp"
#include <map>

namespace libstone::firestone::synth {

enum class Strategy { BottomUp, TypeDirected };

// Goal-directed exact-size search: only request subgoals reachable from root.
// Minimum inhabitant sizes prune impossible rule/size combinations.
template<class Visitor>
EnumerationReport enumerate_typed(const Grammar& g, HoleId root, SearchBudget budget,
                                   Visitor&& visit) {
    (void)g.hole(root);
    detail::validate_budget(budget);
    detail::SearchMeter meter{budget, {}};
    if (!meter.poll()) return meter.report;
    const auto analysis = detail::analyze_grammar(g, root, budget.max_size, [&] { return meter.tick(); });
    if (!analysis || analysis->rules[root].empty()) return meter.report;
    const auto& minimum = analysis->minimum;
    using Goal = std::pair<std::size_t, std::size_t>; // Exact size and maximum height.
    std::vector<std::map<Goal, std::vector<Term>>> cache(g.holes().size());
    auto build = [&](auto&& recurse, HoleId h, Goal goal, bool is_root) -> const std::vector<Term>* {
        if (!meter.tick()) return nullptr;
        const auto [n, height] = goal;
        // A previously built unrestricted goal can serve tighter queries.
        // The parent filters that cell by the remaining height.
        const auto full_height = std::min(n, Expr::max_depth);
        if (height < full_height) {
            const auto full = cache[h].find({n, full_height});
            if (full != cache[h].end()) return &full->second;
        }
        auto [cell, created] = cache[h].try_emplace(goal);
        auto& terms = cell->second;
        if (!created || n < minimum[h] || !height) return &terms;
        std::unordered_set<Term, TermHash, TermEqual> seen;
        auto emit = [&](Term t) {
            if (!meter.tick()) return false;
            if (!seen.insert(t).second) return true;
            if (!meter.retain()) return false;
            if (is_root) {
                const bool stop = visit(t);
                if (!meter.poll()) return false;
                if (stop) { meter.report.status = SearchStatus::Found; return false; }
            }
            terms.push_back(std::move(t));
            return true;
        };
        for (auto index : analysis->rules[h]) {
            if (!meter.tick()) return nullptr;
            const auto& rule = g.hole(h).rules[index];
            if (n < analysis->size_of(rule)) continue;
            if (rule.leaf) {
                if (n == 1 && !emit(rule.leaf)) return nullptr;
                continue;
            }
            if (height == 1) continue;
            std::vector<Term> args;
            auto compose = [&](auto&& self, std::size_t left) -> bool {
                if (!meter.tick()) return false;
                const auto p = args.size();
                if (p == rule.operands.size())
                    return left != 0 || emit(Expr::apply(rule.op, args));
                std::size_t tail = 0;
                for (std::size_t i = p + 1; i < rule.operands.size(); ++i)
                    tail += minimum[rule.operands[i]];
                const auto k = rule.operands[p];
                if (left < tail + minimum[k]) return true;
                const auto high = left - tail;
                const auto low = p + 1 == rule.operands.size() ? high : minimum[k];
                for (auto count = low; count <= high; ++count) {
                    const auto* children = recurse(recurse, k, {count, std::min(count, height - 1)}, false);
                    if (!children) return false;
                    for (const auto& x : *children) {
                        if (x->depth() >= height) {
                            if (!meter.tick()) return false;
                            continue;
                        }
                        args.push_back(x);
                        const auto ok = self(self, left - count);
                        args.pop_back();
                        if (!ok) return false;
                    }
                }
                return true;
            };
            if (!compose(compose, n - 1)) return nullptr;
        }
        return &terms;
    };
    for (std::size_t n = minimum[root]; n <= budget.max_size; ++n)
        if (!build(build, root, {n, std::min(n, Expr::max_depth)}, true)) break;
    return meter.report;
}

template<class Predicate>
SearchResult synthesize_typed(const Grammar& g, HoleId root, SearchBudget budget,
                              Predicate&& accept) {
    Term answer;
    const auto report = enumerate_typed(g, root, budget, [&](const Term& term) {
        if (!accept(term)) return false;
        answer = term;
        return true;
    });
    return {report.status, report.status == SearchStatus::Found ? std::move(answer) : Term{}, report.work};
}

namespace detail {
inline void validate_strategy(Strategy strategy) {
    if (strategy != Strategy::BottomUp && strategy != Strategy::TypeDirected)
        throw std::invalid_argument("invalid synthesis strategy");
}
} // namespace detail

template<class Visitor>
EnumerationReport enumerate_candidates(const Grammar& g, HoleId root, SearchBudget budget,
                                        Strategy strategy, Visitor&& visit) {
    detail::validate_strategy(strategy);
    if (strategy == Strategy::BottomUp)
        return enumerate_bottom_up(g, root, budget, std::forward<Visitor>(visit));
    return enumerate_typed(g, root, budget, std::forward<Visitor>(visit));
}
} // namespace libstone::firestone::synth
#endif
