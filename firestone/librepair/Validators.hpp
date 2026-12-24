#pragma once
#include "Common.hpp"

namespace firestone::repair {
using DiagnosticAnalyzer = std::function<std::optional<diag::Diagnostics>(const diag::SourceManager&)>;
// Require strictly fewer reports of the triggering (code,message) pair and
// no new error/fatal code/message multiplicities. Ignore span shifts. This
// is a heuristic validator; a compiler/test/contract validator is still needed.
inline diag::RepairValidator diagnostic_regression_validator(DiagnosticAnalyzer analyze) {
    if (!analyze) throw std::invalid_argument("missing diagnostic analyzer");
    return [analyze = std::move(analyze)](const auto& before, const auto& after, const auto& target, const auto&) {
        auto old = analyze(before), now = analyze(after);
        if (!old || !now) return diag::ValidationEvidence{diag::ValidationStatus::Unknown, "analysis unavailable"};
        using Key = std::pair<diag::DiagnosticCode, std::string>;
        auto count = [](const auto& diagnostics, bool errors_only) {
            std::map<Key, std::size_t> out;
            for (const auto& d : diagnostics) if (!errors_only || d.severity >= diag::Severity::Error)
                ++out[{d.code, d.message}];
            return out;
        };
        auto old_errors = count(*old, true), new_errors = count(*now, true);
        for (const auto& entry : new_errors) if (entry.second > old_errors[entry.first])
            return diag::ValidationEvidence{diag::ValidationStatus::Fail, "new diagnostic: " + entry.first.first};
        Key key{target.code, target.message};
        if (count(*now, false)[key] >= count(*old, false)[key])
            return diag::ValidationEvidence{diag::ValidationStatus::Fail, "target diagnostic count did not decrease"};
        return diag::ValidationEvidence{diag::ValidationStatus::Pass, "target count decreased without new error identities"};
    };
}
struct ValidationCase {
    std::string name;
    std::function<diag::ValidationEvidence(const diag::SourceManager&)> check;
};
inline diag::RepairValidator case_validator(std::vector<ValidationCase> cases) {
    if (cases.empty()) throw std::invalid_argument("empty validation case suite");
    for (const auto& c : cases) if (c.name.empty() || !c.check) throw std::invalid_argument("invalid validation case");
    return [cases = std::move(cases)](const auto&, const auto& after, const auto&, const auto&) {
        std::string unknown;
        for (const auto& c : cases) {
            diag::ValidationEvidence verdict;
            try { verdict = c.check(after); }
            catch (...) { verdict = {diag::ValidationStatus::Unknown, "case threw"}; }
            if (verdict.status == diag::ValidationStatus::Fail)
                return diag::ValidationEvidence{diag::ValidationStatus::Fail, c.name + ": " + verdict.explanation};
            if (verdict.status != diag::ValidationStatus::Pass && unknown.empty()) unknown = c.name + ": " + verdict.explanation;
        }
        return unknown.empty() ? diag::ValidationEvidence{diag::ValidationStatus::Pass, "all cases passed"} :
                                 diag::ValidationEvidence{diag::ValidationStatus::Unknown, unknown};
    };
}
} // namespace firestone::repair
