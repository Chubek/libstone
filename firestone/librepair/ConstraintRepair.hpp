#pragma once
#include "Common.hpp"
#include <queue>
#include <set>

namespace firestone::repair {
struct RepairConstraint { std::string id; std::size_t weight = 1; bool hard = false; };
struct Relaxation { std::vector<std::string> disabled; std::size_t cost = 0; };
using ConsistencyCheck = std::function<diag::ValidationEvidence(const std::vector<std::string>&)>;
struct ConstraintReport : SearchReport<Relaxation> { bool minimum_proven = false; };

// Cost-ordered weighted soft-constraint relaxation. The callback decides
// consistency under the disabled IDs, e.g. via an SMT solver or type checker.
// Unknown is never mistaken for satisfiable or unsatisfiable. Relaxing a
// constraint localizes a potential fault; it does not itself edit a program.
inline ConstraintReport localize_constraints(const std::vector<RepairConstraint>& constraints,
                                             const ConsistencyCheck& check, SearchLimits limits = {}) {
    if (!check) throw std::invalid_argument("missing consistency oracle");
    std::set<std::string> ids;
    std::vector<RepairConstraint> soft;
    for (const auto& c : constraints) {
        if (c.id.empty() || !ids.insert(c.id).second || !c.weight) throw std::invalid_argument("invalid constraint");
        if (!c.hard) soft.push_back(c);
    }
    ConstraintReport out;
    if (!limits.maximum_states || !limits.maximum_work || !limits.maximum_results) { out.status = SearchStatus::Limit; return out; }
    struct State { std::vector<std::size_t> chosen; std::size_t next = 0, cost = 0; };
    auto later = [](const State& a, const State& b) { return std::tie(a.cost, a.chosen) > std::tie(b.cost, b.chosen); };
    std::priority_queue<State, std::vector<State>, decltype(later)> queue(later);
    queue.push({}); out.states = 1;
    std::optional<std::size_t> best, first_unknown;
    bool truncated = false;
    while (!queue.empty()) {
        auto state = queue.top(); queue.pop();
        if (best && state.cost > *best) break;
        std::vector<std::string> disabled;
        for (auto i : state.chosen) disabled.push_back(soft[i].id);
        if (!consume(out.work, limits.maximum_work)) { truncated = true; break; }
        diag::ValidationEvidence verdict;
        try { verdict = check(disabled); }
        catch (...) { verdict = {diag::ValidationStatus::Unknown, "oracle threw"}; }
        if (verdict.status == diag::ValidationStatus::Pass) {
            if (state.chosen.empty()) { out.status = SearchStatus::AlreadyValid; out.minimum_proven = true; return out; }
            best = state.cost;
            if (out.results.size() >= limits.maximum_results) { truncated = true; break; }
            out.results.push_back({std::move(disabled), state.cost});
            continue; // positive weights: descendants cannot tie
        }
        if (verdict.status != diag::ValidationStatus::Fail && !first_unknown) first_unknown = state.cost;
        if (state.chosen.size() >= limits.maximum_depth || best) continue;
        for (std::size_t i = state.next; i < soft.size(); ++i) {
            if (!consume(out.work, limits.maximum_work)) { truncated = true; break; }
            if (soft[i].weight > limits.maximum_cost - state.cost) continue;
            if (!consume(out.states, limits.maximum_states)) { truncated = true; break; }
            auto next = state;
            next.chosen.push_back(i); next.next = i + 1; next.cost += soft[i].weight;
            queue.push(std::move(next));
        }
        // Keep examining existing frontier after a state cap; no optimality
        // claim is made if a cheaper branch could have been omitted.
    }
    out.minimum_proven = best && !truncated && (!first_unknown || *first_unknown >= *best);
    out.status = truncated ? SearchStatus::Limit :
                 first_unknown && (!best || *first_unknown <= *best) ? SearchStatus::Unknown :
                 best ? SearchStatus::Found : SearchStatus::Exhausted;
    return out;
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
        auto report = localize_constraints(task->constraints, task->check, provider_limits(limits, remaining));
        for (const auto& relaxation : report.results) {
            auto proposed = task->render(relaxation);
            if (!proposed || proposed->explanation.empty() || proposed->edits.empty() ||
                !diag::valid_applicability(proposed->applicability) ||
                proposed->applicability == diag::Applicability::HasPlaceholders) continue;
            proposed->applicability = diag::Applicability::MaybeIncorrect;
            if (!diag::preview_fix(sources, *proposed)) continue;
            results.push_back({"constraint:" + std::to_string(results.size()), std::move(*proposed), relaxation.cost});
        }
        return results;
    };
}
} // namespace firestone::repair
