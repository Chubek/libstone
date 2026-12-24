#pragma once
#include "PatchComposition.hpp"

namespace firestone::repair {
struct MutationSite {
    std::string id;
    diag::SourceSpan span;
    std::vector<std::string> replacements;
    std::size_t cost = 1;
    bool optional = true;
};
// A frontend selects eligible sites (operators, constants, guards, calls,
// statements) and supplies replacements; never mutate arbitrary source bytes.
inline SearchReport<diag::RepairCandidate> mutate_sites(const diag::SourceManager& sources,
    const std::vector<MutationSite>& sites, SearchLimits limits = {}) {
    SearchReport<diag::RepairCandidate> early;
    std::vector<ChoiceGroup> groups;
    for (const auto& site : sites) {
        if (!consume(early.work, limits.maximum_work)) { early.status = SearchStatus::Limit; return early; }
        if (!sources.valid(site.span)) throw std::invalid_argument("invalid mutation span");
        ChoiceGroup group{site.id, {}, site.optional};
        std::set<std::string> seen;
        for (const auto& replacement : site.replacements) {
            if (!consume(early.work, limits.maximum_work)) { early.status = SearchStatus::Limit; return early; }
            if (replacement == sources.slice(site.span) || !seen.insert(replacement).second) continue;
            group.alternatives.push_back({site.id + ":" + std::to_string(group.alternatives.size()),
                diag::fix("mutate " + site.id, {diag::make_edit(sources, site.span, replacement)},
                          diag::Applicability::MaybeIncorrect), site.cost});
        }
        groups.push_back(std::move(group));
    }
    limits.maximum_work -= early.work;
    auto report = compose_repairs(sources, groups, limits);
    report.work += early.work;
    return report;
}
using MutationSites = std::function<std::vector<MutationSite>(const diag::SourceManager&, const diag::Diagnostic&)>;
inline diag::RepairProvider mutation_provider(MutationSites sites, SearchLimits limits = {}) {
    if (!sites) throw std::invalid_argument("missing mutation site selector");
    return [sites = std::move(sites), limits](const auto& sources, const auto& diagnostic, std::size_t remaining) {
        if (!remaining) return std::vector<diag::RepairCandidate>{};
        return mutate_sites(sources, sites(sources, diagnostic), provider_limits(limits, remaining)).results;
    };
}
} // namespace firestone::repair
