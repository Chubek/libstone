#pragma once
#include "EditDistance.hpp"
#include "../libsema/ConversionCheck.hpp"
#include "../libsema/SymbolTable.hpp"

namespace firestone::repair {
struct VisibleName {
    std::string name;
    ir::Type type;
    std::size_t scope_distance = 0;
};
struct TypoOptions {
    std::size_t maximum_distance = 2;
    std::optional<ir::Type> expected_type;
    bool allow_widening = true;
};
inline std::vector<VisibleName> visible_names(const sema::SymbolTable& symbols, sema::ScopeId scope) {
    std::vector<VisibleName> out;
    for (const auto& symbol : symbols.visible(scope))
        out.push_back({symbol.name, symbol.type,
                       symbols.declaring_scope(scope, symbol.name) == scope ? 0u : 1u});
    return out;
}

// Frontends supply just the names visible at the diagnostic position.
// Candidates must satisfy the optional expected type without an explicit cast.
inline SearchReport<diag::RepairCandidate> repair_typo(const diag::SourceManager& sources, const diag::SourceSpan& span,
                                                       const std::vector<VisibleName>& names, TypoOptions options = {},
                                                       SearchLimits limits = {}) {
    SearchReport<diag::RepairCandidate> report;
    if (!sources.valid(span) || span.empty()) return report;
    auto spelling = sources.slice(span);
    struct Choice { std::string name; std::size_t distance, type_rank, scope; };
    std::vector<Choice> choices;
    for (const auto& name : names) {
        if (!consume(report.states, limits.maximum_states) || !consume(report.work, limits.maximum_work)) {
            report.status = SearchStatus::Limit; break;
        }
        if (name.name.empty() || name.name == spelling) continue;
        auto difference = name.name.size() > spelling.size() ? name.name.size() - spelling.size() : spelling.size() - name.name.size();
        if (difference > options.maximum_distance) continue;
        std::size_t type_rank = 0;
        if (options.expected_type) {
            auto rank = sema::classify_conversion(name.type, *options.expected_type);
            if (rank == sema::ConversionRank::Widening && options.allow_widening) type_rank = 1;
            else if (rank != sema::ConversionRank::Exact) continue;
        }
        auto distance = edit_distance(spelling, name.name, limits.maximum_work - report.work);
        report.work += distance.work;
        if (!distance.distance) { report.status = SearchStatus::Limit; break; }
        if (*distance.distance > options.maximum_distance || *distance.distance > limits.maximum_cost) continue;
        choices.push_back({name.name, *distance.distance, type_rank, name.scope_distance});
    }
    std::sort(choices.begin(), choices.end(), [](const auto& a, const auto& b) {
        return std::tie(a.distance, a.type_rank, a.scope, a.name) < std::tie(b.distance, b.type_rank, b.scope, b.name);
    });
    std::set<std::string> seen;
    for (const auto& choice : choices) if (seen.insert(choice.name).second) {
        if (report.results.size() >= limits.maximum_results) { report.status = SearchStatus::Limit; break; }
        report.results.push_back(make_candidate(sources, span, choice.name, "typo:" + choice.name,
            "replace with visible compatible name " + choice.name, choice.distance));
    }
    if (report.status != SearchStatus::Limit && !report.results.empty()) report.status = SearchStatus::Found;
    return report;
}
using NameLookup = std::function<std::vector<VisibleName>(const diag::SourceManager&, const diag::Diagnostic&)>;
inline diag::RepairProvider typo_provider(NameLookup lookup, TypoOptions options = {}, SearchLimits limits = {}) {
    if (!lookup) throw std::invalid_argument("missing name lookup");
    return [lookup = std::move(lookup), options, limits](const auto& sources, const auto& diagnostic, std::size_t remaining) {
        if (!diagnostic.primary || !remaining) return std::vector<diag::RepairCandidate>{};
        return repair_typo(sources, *diagnostic.primary, lookup(sources, diagnostic), options,
                           provider_limits(limits, remaining)).results;
    };
}
} // namespace firestone::repair
