#pragma once
#include "Common.hpp"
#include "../librewrite/Rewrite.hpp"
#include "../librewrite/Traversal.hpp"

namespace firestone::repair {
struct RewriteSite {
    diag::SourceSpan span;
    rewrite::Term term;
};
using RewritePrinter = std::function<std::optional<std::string>(const rewrite::Term&)>;
using RewriteSites = std::function<std::vector<RewriteSite>(const diag::SourceManager&, const diag::Diagnostic&)>;

// Each site is a source-mapped subtree supplied by a frontend. Apply single
// rule rewrites, not an unrestricted fixpoint rewrite of the entire program.
inline SearchReport<diag::RepairCandidate> repair_rewrites(const diag::SourceManager& sources,
    const std::vector<RewriteSite>& sites, const std::vector<rewrite::Rule>& rules,
    const RewritePrinter& print, SearchLimits limits = {}) {
    if (!print) throw std::invalid_argument("missing rewrite printer");
    SearchReport<diag::RepairCandidate> out;
    std::set<std::pair<diag::SourceSpan, std::string>> seen;
    for (const auto& site : sites) {
        if (!consume(out.states, limits.maximum_states)) { out.status = SearchStatus::Limit; break; }
        if (!sources.valid(site.span)) continue;
        for (const auto& rule : rules) {
            if (!consume(out.work, limits.maximum_work)) { out.status = SearchStatus::Limit; return out; }
            if (!limits.maximum_cost) continue;
            auto bindings = rewrite::match(rule.lhs, site.term);
            if (!bindings || (rule.guard && !rule.guard(*bindings))) continue;
            auto changed = rewrite::substitute(rule.rhs, *bindings);
            if (changed == site.term) continue;
            auto text = print(changed);
            if (!text || *text == sources.slice(site.span) || !seen.emplace(site.span, *text).second) continue;
            if (out.results.size() >= limits.maximum_results) { out.status = SearchStatus::Limit; return out; }
            out.results.push_back(make_candidate(sources, site.span, std::move(*text),
                "rewrite:" + rule.name + ":" + std::to_string(out.results.size()), "apply rewrite rule " + rule.name, 1));
        }
    }
    if (out.status != SearchStatus::Limit && !out.results.empty()) out.status = SearchStatus::Found;
    return out;
}
inline diag::RepairProvider rewrite_provider(RewriteSites sites, std::vector<rewrite::Rule> rules,
                                              RewritePrinter print, SearchLimits limits = {}) {
    if (!sites || !print) throw std::invalid_argument("missing rewrite frontend callback");
    return [sites = std::move(sites), rules = std::move(rules), print = std::move(print), limits]
           (const auto& sources, const auto& diagnostic, std::size_t remaining) {
        if (!remaining) return std::vector<diag::RepairCandidate>{};
        return repair_rewrites(sources, sites(sources, diagnostic), rules, print, provider_limits(limits, remaining)).results;
    };
}
} // namespace firestone::repair
