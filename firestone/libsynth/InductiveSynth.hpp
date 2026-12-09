#ifndef FIRESTONE_LIBSYNTH_INDUCTIVE_SYNTH_HPP
#define FIRESTONE_LIBSYNTH_INDUCTIVE_SYNTH_HPP
#include "TypeDirectedSynthesis.hpp"
#include <map>

namespace libstone::firestone::synth {

inline bool agrees_all(const Term& t, std::span<const Example> examples) {
    return std::all_of(examples.begin(), examples.end(), [&](const Example& e) { return agrees(t, e); });
}

inline SearchResult synthesize_examples(const Grammar& g, HoleId root, std::span<const Example> examples,
                                        SearchBudget budget = {}, Strategy strategy = Strategy::BottomUp) {
    validate_examples(g, root, examples);
    detail::validate_budget(budget);
    detail::validate_strategy(strategy);
    // Duplicate input tuples with conflicting outputs are unsatisfiable exactly.
    // Use ordered lookup to avoid quadratic scans and preserve deterministic work.
    std::map<Inputs, Value> seen;
    for (const auto& e : examples) {
        auto [it, fresh] = seen.emplace(e.inputs, e.output);
        if (!fresh && it->second != e.output) return {};
    }
    Term solution;
    auto report = enumerate_candidates(g, root, budget, strategy, [&](const Term& t) {
        if (!agrees_all(t, examples)) return false;
        solution = t;
        return true;
    });
    return {report.status, report.status == SearchStatus::Found ? std::move(solution) : Term{}, report.work};
}

} // namespace libstone::firestone::synth
#endif
