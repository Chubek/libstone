#pragma once
#include "Common.hpp"
#include <queue>
#include <set>

namespace firestone::repair {
struct RepairConstraint { std::string id; std::size_t weight = 1; bool hard = false; };
struct Relaxation { std::vector<std::string> disabled; std::size_t cost = 0; };
using ConsistencyCheck = std::function<diag::ValidationEvidence(const std::vector<std::string>&)>;
struct ConstraintReport : SearchReport<Relaxation> { bool minimum_proven = false; };

namespace detail {
// Cost-ordered weighted soft-constraint relaxation. The callback decides
// consistency under the disabled IDs, e.g. via an SMT solver or type checker.
// Unknown is never mistaken for satisfiable or unsatisfiable. Relaxing a
// constraint localizes a potential fault; it does not itself edit a program.
template<class Accept>
ConstraintReport search_constraints(const std::vector<RepairConstraint>& constraints,
                                   const ConsistencyCheck& check, SearchLimits limits, Accept accept) {
    if (!check) throw std::invalid_argument("missing consistency oracle");
    std::set<std::string> ids;
    std::vector<std::size_t> soft;
    for (std::size_t i = 0; i < constraints.size(); ++i) {
        const auto& c = constraints[i];
        if (c.id.empty() || !ids.insert(c.id).second || !c.weight) throw std::invalid_argument("invalid constraint");
        if (!c.hard) soft.push_back(i);
    }
    ConstraintReport out;
    if (!limits.maximum_states || !limits.maximum_work || !limits.maximum_results) { out.status = SearchStatus::Limit; return out; }
    auto weight = [&](std::size_t i) { return constraints[soft[i]].weight; };
    std::stable_sort(soft.begin(), soft.end(), [&](auto a, auto b) { return constraints[a].weight < constraints[b].weight; });
    struct State { std::vector<std::size_t> chosen; std::size_t cost = 0; };
    auto later = [](const State& a, const State& b) { return std::tie(a.cost, a.chosen) > std::tie(b.cost, b.chosen); };
    std::priority_queue<State, std::vector<State>, decltype(later)> queue(later);
    queue.push({}); out.states = 1;
    std::optional<std::size_t> best, first_unknown, cheapest_omission;
    auto omit = [&](std::size_t cost) {
        if (!cheapest_omission || cost < *cheapest_omission) cheapest_omission = cost;
    };
    while (!queue.empty()) {
        auto state = queue.top(); queue.pop();
        if (best && state.cost > *best) break;
        if (!consume(out.work, limits.maximum_work)) { omit(state.cost); break; }
        std::vector<std::size_t> input_order;
        for (auto i : state.chosen) input_order.push_back(soft[i]);
        std::sort(input_order.begin(), input_order.end());
        Relaxation relaxation{{}, state.cost};
        for (auto i : input_order) relaxation.disabled.push_back(constraints[i].id);
        diag::ValidationEvidence verdict;
        try { verdict = check(relaxation.disabled); }
        catch (...) { verdict = {diag::ValidationStatus::Unknown, "oracle threw"}; }
        if (verdict.status == diag::ValidationStatus::Pass) {
            if (state.chosen.empty()) { out.status = SearchStatus::AlreadyValid; out.minimum_proven = true; return out; }
            if (accept(relaxation)) {
                best = state.cost;
                if (out.results.size() >= limits.maximum_results) { omit(state.cost); break; }
                out.results.push_back(std::move(relaxation));
            }
        } else if (verdict.status != diag::ValidationStatus::Fail && !first_unknown) {
            first_unknown = state.cost;
        }
        // Generate each subset once: append the next index or advance the
        // last index. Both edges have nondecreasing cost, so an omitted
        // frontier state bounds all of its omitted descendants.
        auto next_index = state.chosen.empty() ? 0 : state.chosen.back() + 1;
        if (next_index == soft.size()) continue;
        auto enqueue = [&](bool replace_last, std::size_t base_cost) {
            if (weight(next_index) > limits.maximum_cost - base_cost) return;
            auto cost = base_cost + weight(next_index);
            if (best && cost > *best) return;
            if (!consume(out.work, limits.maximum_work) || !consume(out.states, limits.maximum_states)) {
                omit(cost);
                return;
            }
            auto next = state;
            if (replace_last) next.chosen.back() = next_index;
            else next.chosen.push_back(next_index);
            next.cost = cost;
            queue.push(std::move(next));
        };
        if (!state.chosen.empty()) enqueue(true, state.cost - weight(state.chosen.back()));
        if (state.chosen.size() < limits.maximum_depth) enqueue(false, state.cost);
    }
    const bool truncated = cheapest_omission && (!best || *cheapest_omission <= *best);
    out.minimum_proven = best && (!cheapest_omission || *cheapest_omission >= *best) &&
                         (!first_unknown || *first_unknown >= *best);
    out.status = truncated ? SearchStatus::Limit :
                 first_unknown && (!best || *first_unknown <= *best) ? SearchStatus::Unknown :
                 best ? SearchStatus::Found : SearchStatus::Exhausted;
    return out;
}
} // namespace detail

inline ConstraintReport localize_constraints(const std::vector<RepairConstraint>& constraints,
                                             const ConsistencyCheck& check, SearchLimits limits = {}) {
    return detail::search_constraints(constraints, check, limits, [](const Relaxation&) { return true; });
}
// Convert a relaxation into a concrete source edit only through a frontend
// mapping. A consistent relaxed problem does not establish that the edited
// program satisfies the original constraints.
struct ConstraintRepairTask {
    std::vector<RepairConstraint> constraints;
    ConsistencyCheck check;
    std::function<std::optional<diag::FixIt>(const Relaxation&)> render;
};
using ConstraintTaskFactory = std::function<std::optional<ConstraintRepairTask>(
    const diag::SourceManager&, const diag::Diagnostic&)>;
inline diag::RepairProvider constraint_provider(ConstraintTaskFactory factory, SearchLimits limits = {}) {
    if (!factory) throw std::invalid_argument("missing constraint repair task factory");
    return [factory = std::move(factory), limits](const auto& sources, const auto& diagnostic, std::size_t remaining) {
        std::vector<diag::RepairCandidate> results;
        if (!remaining) return results;
        auto task = factory(sources, diagnostic);
        if (!task || !task->check || !task->render) return results;
        auto bounded = provider_limits(limits, remaining);
        detail::search_constraints(task->constraints, task->check, bounded, [&](const Relaxation& relaxation) {
            auto proposed = task->render(relaxation);
            if (!proposed || !detail::concrete_fix(*proposed)) return false;
            proposed->applicability = diag::Applicability::MaybeIncorrect;
            if (!diag::preview_fix(sources, *proposed)) return false;
            if (results.size() < bounded.maximum_results)
                results.push_back({"constraint:" + std::to_string(results.size()), std::move(*proposed), relaxation.cost});
            return true;
        });
        return results;
    };
}
} // namespace firestone::repair
