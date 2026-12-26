#pragma once
#include "Common.hpp"
#include <set>

namespace firestone::repair {
struct RepairChoice { std::string id; diag::FixIt proposal; std::size_t cost = 1; };
struct ChoiceGroup { std::string id; std::vector<RepairChoice> alternatives; bool optional = true; };

// Select at most one alternative per group. Search is bounded DFS, not a
// claim of global optimality when truncated. Each result is checked against
// the original source snapshot and deduplicated by actual changed file bytes.
inline SearchReport<diag::RepairCandidate> compose_repairs(const diag::SourceManager& sources,
    const std::vector<ChoiceGroup>& groups, SearchLimits limits = {}) {
    SearchReport<diag::RepairCandidate> out;
    using Changes = std::vector<std::pair<diag::FileId, std::string>>;
    std::map<Changes, std::size_t> seen;
    std::set<std::string> group_ids;
    for (const auto& group : groups) {
        if (group.id.empty() || !group_ids.insert(group.id).second) throw std::invalid_argument("invalid or duplicate choice group");
        for (const auto& choice : group.alternatives)
            if (choice.id.empty()) throw std::invalid_argument("empty choice identity");
    }
    // Avoid stack exhaustion independently of caller's work budget.
    if (groups.size() > 256) { out.status = SearchStatus::Limit; return out; }
    diag::TextEdits edits;
    std::function<void(std::size_t, std::size_t, std::size_t)> visit;
    visit = [&](std::size_t group_index, std::size_t count, std::size_t cost) {
        if (out.status == SearchStatus::Limit) return;
        if (!consume(out.states, limits.maximum_states) || !consume(out.work, limits.maximum_work)) {
            out.status = SearchStatus::Limit; return;
        }
        if (group_index == groups.size()) {
            if (edits.empty()) return;
            auto checked = diag::preview_edits(sources, edits);
            if (!checked) return;
            Changes changes;
            for (const auto& f : checked.sources->files())
                if (f.second.text() != sources.file(f.first).text()) changes.emplace_back(f.first, f.second.text());
            auto prior = seen.find(changes);
            if (prior != seen.end()) {
                auto& candidate = out.results[prior->second];
                if (cost < candidate.cost) {
                    candidate.proposal = diag::fix("combine " + std::to_string(count) + " repair alternatives",
                                                   edits, diag::Applicability::MaybeIncorrect);
                    candidate.cost = cost;
                }
                return;
            }
            if (out.results.size() >= limits.maximum_results) { out.status = SearchStatus::Limit; return; }
            seen.emplace(std::move(changes), out.results.size());
            out.results.push_back({"composition:" + std::to_string(out.results.size()),
                diag::fix("combine " + std::to_string(count) + " repair alternatives", edits, diag::Applicability::MaybeIncorrect), cost});
            return;
        }
        const auto& group = groups[group_index];
        if (group.optional) visit(group_index + 1, count, cost);
        if (count >= limits.maximum_depth) return;
        for (const auto& choice : group.alternatives) {
            if (out.status == SearchStatus::Limit) break;
            if (!consume(out.work, limits.maximum_work)) { out.status = SearchStatus::Limit; break; }
            if (choice.cost > limits.maximum_cost - cost || choice.proposal.edits.empty() ||
                !diag::valid_applicability(choice.proposal.applicability) ||
                choice.proposal.applicability == diag::Applicability::HasPlaceholders) continue;
            bool conflict = false;
            for (const auto& edit : choice.proposal.edits) {
                for (const auto& prior : edits) if (diag::edits_conflict(edit.span, prior.span)) { conflict = true; break; }
                if (conflict) break;
            }
            if (conflict) continue;
            auto previous = edits.size();
            edits.insert(edits.end(), choice.proposal.edits.begin(), choice.proposal.edits.end());
            visit(group_index + 1, count + 1, cost + choice.cost);
            edits.resize(previous);
        }
    };
    visit(0, 0, 0);
    std::stable_sort(out.results.begin(), out.results.end(), [](const auto& a, const auto& b) { return a.cost < b.cost; });
    if (out.status != SearchStatus::Limit && !out.results.empty()) out.status = SearchStatus::Found;
    return out;
}
using CompositionFactory = std::function<std::vector<ChoiceGroup>(const diag::SourceManager&, const diag::Diagnostic&)>;
inline diag::RepairProvider composition_provider(CompositionFactory factory, SearchLimits limits = {}) {
    if (!factory) throw std::invalid_argument("missing composition factory");
    return [factory = std::move(factory), limits](const auto& sources, const auto& diagnostic, std::size_t remaining) {
        if (!remaining) return std::vector<diag::RepairCandidate>{};
        return compose_repairs(sources, factory(sources, diagnostic), provider_limits(limits, remaining)).results;
    };
}
} // namespace firestone::repair
