#pragma once
#include "Common.hpp"

namespace firestone::repair {
struct RepairRule {
    std::string id;
    std::function<bool(const diag::SourceManager&, const diag::Diagnostic&)> matches;
    std::function<std::optional<diag::FixIt>(const diag::SourceManager&, const diag::Diagnostic&)> transform;
    std::size_t cost = 1;
};
class RuleBank {
public:
    void add(RepairRule rule) {
        if (rule.id.empty() || !rule.matches || !rule.transform) throw std::invalid_argument("invalid repair rule");
        for (const auto& previous : rules_) if (previous.id == rule.id) throw std::invalid_argument("duplicate repair rule");
        rules_.push_back(std::move(rule));
    }
    SearchReport<diag::RepairCandidate> propose(const diag::SourceManager& sources, const diag::Diagnostic& diagnostic,
                                                SearchLimits limits = {}) const {
        SearchReport<diag::RepairCandidate> report;
        for (const auto& rule : rules_) {
            if (!consume(report.states, limits.maximum_states) || !consume(report.work, limits.maximum_work)) {
                report.status = SearchStatus::Limit; break;
            }
            if (rule.cost > limits.maximum_cost || !rule.matches(sources, diagnostic)) continue;
            auto fix = rule.transform(sources, diagnostic);
            if (!fix || !detail::concrete_fix(*fix)) continue;
            if (!diag::preview_fix(sources, *fix)) continue;
            if (report.results.size() >= limits.maximum_results) { report.status = SearchStatus::Limit; break; }
            report.results.push_back({"rule:" + rule.id, std::move(*fix), rule.cost});
        }
        std::stable_sort(report.results.begin(), report.results.end(), [](const auto& a, const auto& b) { return a.cost < b.cost; });
        if (report.status != SearchStatus::Limit && !report.results.empty()) report.status = SearchStatus::Found;
        return report;
    }
    diag::RepairProvider provider(SearchLimits limits = {}) const {
        return [bank = *this, limits](const auto& sources, const auto& diagnostic, std::size_t remaining) {
            if (!remaining) return std::vector<diag::RepairCandidate>{};
            return bank.propose(sources, diagnostic, provider_limits(limits, remaining)).results;
        };
    }
private:
    std::vector<RepairRule> rules_;
};
// Match both diagnostic identity and exact old bytes. A zero-width primary
// span with an empty expected string is a localized insertion rule.
inline RepairRule literal_rule(std::string id, diag::DiagnosticCode code, std::string expected,
                               std::string replacement, std::string explanation,
                               diag::Applicability applicability = diag::Applicability::MaybeIncorrect,
                               std::size_t cost = 1) {
    if (code.empty() || explanation.empty() || expected == replacement || !diag::valid_applicability(applicability))
        throw std::invalid_argument("invalid literal repair rule");
    return {std::move(id),
        [code = std::move(code), expected = std::move(expected)](const auto& sources, const auto& diagnostic) {
            return diagnostic.code == code && diagnostic.primary && sources.valid(*diagnostic.primary) &&
                   sources.slice(*diagnostic.primary) == expected;
        },
        [replacement = std::move(replacement), explanation = std::move(explanation), applicability]
        (const auto& sources, const auto& diagnostic) -> std::optional<diag::FixIt> {
            if (!diagnostic.primary || !sources.valid(*diagnostic.primary)) return {};
            return diag::fix(explanation, {diag::make_edit(sources, *diagnostic.primary, replacement)}, applicability);
        }, cost};
}
} // namespace firestone::repair
