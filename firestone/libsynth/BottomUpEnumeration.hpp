#ifndef FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP
#define FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP
#include "HoleTypes.hpp"
#include <unordered_set>
#include <chrono>

namespace libstone::firestone::synth {

struct SearchBudget {
    std::size_t max_size = 7; // Tree nodes, not distinct DAG nodes.
    std::size_t max_work = 100000;
    std::size_t max_terms = 10000; // Retained terms across all nonterminals.
    std::size_t max_solver_calls = 256;
    std::optional<std::chrono::steady_clock::time_point> deadline = std::nullopt;
};
struct EnumerationReport {
    SearchStatus status = SearchStatus::Exhausted;
    std::size_t work = 0;
    std::size_t retained = 0;
};

namespace detail {
inline void validate_budget(SearchBudget b) {
    if (b.max_size > Expr::max_nodes)
        throw std::invalid_argument("search max_size exceeds the expression node limit");
}
inline bool can_apply(std::span<const Term> args) {
    return std::none_of(args.begin(), args.end(),
                        [](const Term& t) { return t->depth() == Expr::max_depth; });
}
inline bool deadline_elapsed(const SearchBudget& budget) {
    return budget.deadline && std::chrono::steady_clock::now() >= *budget.deadline;
}
struct SearchMeter {
    SearchBudget budget;
    EnumerationReport report;
    bool poll() {
        if (deadline_elapsed(budget)) { report.status = SearchStatus::Limit; return false; }
        return true;
    }
    bool tick() {
        if (!poll()) return false;
        if (report.work == budget.max_work) { report.status = SearchStatus::Limit; return false; }
        ++report.work;
        return true;
    }
    bool retain() {
        if (report.retained == budget.max_terms) { report.status = SearchStatus::Limit; return false; }
        ++report.retained;
        return true;
    }
};
} // namespace detail

// Visit each distinct root term by increasing size. Return true from visit to stop.
// No observational pruning: distinct terms remain available to every parent.
template<class Visitor>
EnumerationReport enumerate_bottom_up(const Grammar& g, HoleId root, SearchBudget budget,
                                       Visitor&& visit) {
    (void)g.hole(root);
    detail::validate_budget(budget);
    detail::SearchMeter meter{budget, {}};
    if (!meter.poll()) return meter.report;
    const auto analysis = detail::analyze_grammar(g, root, budget.max_size, [&] { return meter.tick(); });
    if (!analysis || analysis->rules[root].empty()) return meter.report;
    using Terms = std::vector<Term>;
    std::vector<std::unordered_map<std::size_t, Terms>> table(g.holes().size());
    for (std::size_t size = 1; size <= budget.max_size; ++size) {
        for (HoleId id = 0; id < g.holes().size(); ++id) {
            if (size < analysis->minimum[id] || size > analysis->maximum[id]) continue;
            std::unordered_set<Term, TermHash, TermEqual> seen;
            auto emit = [&](Term t) {
                if (!meter.tick()) return false;
                if (!seen.insert(t).second) return true;
                if (!meter.retain()) return false;
                table[id][size].push_back(t);
                if (id == root) {
                    const bool stop = visit(t);
                    if (!meter.poll()) return false;
                    if (stop) { meter.report.status = SearchStatus::Found; return false; }
                }
                return true;
            };
            for (auto index : analysis->rules[id]) {
                if (!meter.tick()) return meter.report;
                const auto& rule = g.hole(id).rules[index];
                if (size < analysis->size_of(rule)) continue;
                if (rule.leaf) {
                    if (size == 1 && !emit(rule.leaf)) return meter.report;
                    continue;
                }
                std::vector<Term> args;
                auto product = [&](auto&& recurse, std::size_t remaining) -> bool {
                    if (!meter.tick()) return false;
                    const auto pos = args.size(), slots = rule.operands.size() - pos;
                    if (!slots)
                        return remaining != 0 || !detail::can_apply(args) ||
                               emit(Expr::apply(rule.op, args));
                    std::size_t tail = 0;
                    for (auto i = pos + 1; i < rule.operands.size(); ++i)
                        tail += analysis->minimum[rule.operands[i]];
                    const auto child = rule.operands[pos];
                    if (remaining < tail + analysis->minimum[child]) return true;
                    const auto high = remaining - tail;
                    const auto low = slots == 1 ? high : analysis->minimum[child];
                    for (auto n = low; n <= high; ++n) {
                        if (!meter.tick()) return false;
                        const auto found = table[child].find(n);
                        if (found == table[child].end()) continue;
                        for (const auto& t : found->second) {
                            args.push_back(t);
                            const auto ok = recurse(recurse, remaining - n);
                            args.pop_back();
                            if (!ok) return false;
                        }
                    }
                    return true;
                };
                if (!product(product, size - 1)) return meter.report;
            }
        }
    }
    return meter.report;
}

} // namespace libstone::firestone::synth
#endif
