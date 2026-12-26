#pragma once
#include "RepairRanking.hpp"
#include <functional>

namespace firestone::diag {
// Providers can wrap AST rewrites, solvers, synthesizers, or other methods.
// The remaining candidate budget is advisory to trusted callbacks; the
// engine independently limits the returned list and validator invocations.
using RepairProvider = std::function<std::vector<RepairCandidate>(
    const SourceManager&, const Diagnostic&, std::size_t)>;
using RepairValidator = std::function<ValidationEvidence(
    const SourceManager&, const SourceManager&, const Diagnostic&, const RepairCandidate&)>;

struct RepairLimits {
    std::size_t maximum_candidates = 128;
    std::size_t maximum_validation_calls = 512;
};
struct ProviderIssue { std::string provider, message; };
struct RepairReport {
    std::vector<RepairEvaluation> candidates;
    std::vector<ProviderIssue> provider_issues;
    std::size_t validation_calls = 0;
    bool candidate_limit_reached = false;
    bool validation_limit_reached = false;
};
struct RepairApplyResult {
    RepairEvaluation evaluation;
    bool applied = false;
};

class RepairEngine {
public:
    void add_provider(std::string name, RepairProvider provider) {
        add_named(providers_, std::move(name), std::move(provider));
    }
    void add_validator(std::string name, RepairValidator validator) {
        add_named(validators_, std::move(name), std::move(validator));
    }
    RepairEvaluation validate(const SourceManager& sources, const Diagnostic& diagnostic,
                              RepairCandidate candidate, RepairLimits limits = {}) const {
        const SourceManager original = sources;
        std::size_t calls = 0;
        bool exhausted = false;
        return evaluate(original, diagnostic, std::move(candidate), {}, limits, calls, exhausted).evaluation;
    }
    RepairReport repair(const SourceManager& sources, const Diagnostic& diagnostic, RepairLimits limits = {}) const {
        const SourceManager original = sources;
        RepairReport out;
        for (const auto& provider : providers_) {
            if (out.candidates.size() >= limits.maximum_candidates) { out.candidate_limit_reached = true; break; }
            auto remaining = limits.maximum_candidates - out.candidates.size();
            std::vector<RepairCandidate> proposed;
            try { proposed = provider.second(original, diagnostic, remaining); }
            catch (const std::exception& e) { out.provider_issues.push_back({provider.first, e.what()}); continue; }
            catch (...) { out.provider_issues.push_back({provider.first, "provider threw"}); continue; }
            if (proposed.size() > remaining) {
                out.candidate_limit_reached = true;
                proposed.resize(remaining);
            }
            for (auto& candidate : proposed)
                out.candidates.push_back(evaluate(original, diagnostic, std::move(candidate), provider.first,
                                                  limits, out.validation_calls, out.validation_limit_reached).evaluation);
        }
        if (out.candidates.size() == limits.maximum_candidates) out.candidate_limit_reached = true;
        rank_repairs(out.candidates);
        return out;
    }
    // Explicit application in memory. Re-run every registered validator against
    // the CURRENT input, rather than trusting a possibly stale prior report.
    // Passing validators is evidence under caller-defined checks, not a proof
    // of whole-program correctness. Commit the exact validated snapshot only
    // if the input project has not changed during the callbacks.
    RepairApplyResult apply_repair(SourceManager& sources, const Diagnostic& diagnostic,
                                   RepairCandidate candidate, bool allow_uncertain = false,
                                   RepairLimits limits = {}) const {
        const SourceManager original = sources;
        std::size_t calls = 0;
        bool exhausted = false;
        auto evaluated = evaluate(original, diagnostic, std::move(candidate), {}, limits, calls, exhausted);
        RepairApplyResult result{std::move(evaluated.evaluation), false};
        if (!evaluated.sources) return result;
        const auto& proposal = result.evaluation.candidate.proposal;
        if (!allow_uncertain && proposal.applicability != Applicability::MachineApplicable) return result;
        if (!same_sources(original, sources)) {
            result.evaluation.state = RepairState::Inconclusive;
            result.evaluation.explanation = "source project changed during validation";
            return result;
        }
        sources.swap(*evaluated.sources);
        result.applied = true;
        return result;
    }
private:
    struct EvaluatedRepair {
        RepairEvaluation evaluation;
        std::optional<SourceManager> sources;
    };

    static bool same_sources(const SourceManager& original, const SourceManager& current) {
        if (original.files().size() != current.files().size()) return false;
        return std::equal(original.files().begin(), original.files().end(), current.files().begin(),
                          [](const auto& a, const auto& b) {
            return a.first == b.first && a.second.revision() == b.second.revision() &&
                   a.second.matches_snapshot(b.second.snapshot());
        });
    }

    template<class Callback>
    static void add_named(std::vector<std::pair<std::string, Callback>>& list, std::string name, Callback callback) {
        if (name.empty() || !callback) throw std::invalid_argument("invalid repair extension");
        for (const auto& entry : list) if (entry.first == name) throw std::invalid_argument("duplicate repair extension");
        list.emplace_back(std::move(name), std::move(callback));
    }

    EvaluatedRepair evaluate(const SourceManager& sources, const Diagnostic& diagnostic,
                             RepairCandidate candidate, std::string provider, RepairLimits limits,
                             std::size_t& calls, bool& exhausted) const {
        EvaluatedRepair result;
        auto& out = result.evaluation;
        out.candidate = std::move(candidate);
        out.provider = std::move(provider);
        const auto& proposal = out.candidate.proposal;
        if (out.candidate.id.empty() || proposal.explanation.empty() || proposal.edits.empty() ||
            (!valid_applicability(proposal.applicability) || proposal.applicability == Applicability::HasPlaceholders)) {
            out.state = RepairState::Rejected;
            out.explanation = "missing candidate identity, concrete edits, or explanation";
            return result;
        }
        auto edited = preview_fix(sources, proposal);
        if (!edited) {
            out.state = RepairState::Rejected;
            out.edit_errors = std::move(edited.errors);
            out.explanation = "edit transaction failed";
            return result;
        }
        if (validators_.empty()) { out.explanation = "no validators configured"; return result; }
        bool unknown = false;
        for (const auto& validator : validators_) {
            if (calls >= limits.maximum_validation_calls) {
                exhausted = true;
                out.state = RepairState::Inconclusive;
                out.explanation = "validation budget exhausted";
                return result;
            }
            ++calls;
            ValidationEvidence evidence;
            try { evidence = validator.second(sources, *edited.sources, diagnostic, out.candidate); }
            catch (const std::exception& e) { evidence = {ValidationStatus::Unknown, e.what()}; }
            catch (...) { evidence = {ValidationStatus::Unknown, "validator threw"}; }
            if (evidence.status != ValidationStatus::Pass && evidence.status != ValidationStatus::Fail &&
                evidence.status != ValidationStatus::Unknown)
                evidence = {ValidationStatus::Unknown, "invalid validator status"};
            const auto status = evidence.status;
            out.validation.push_back({validator.first, std::move(evidence)});
            if (status == ValidationStatus::Fail) {
                out.state = RepairState::Rejected;
                out.explanation = "validator rejected candidate";
                return result;
            }
            unknown |= status == ValidationStatus::Unknown;
        }
        out.state = unknown ? RepairState::Inconclusive : RepairState::Validated;
        out.explanation = unknown ? "validation incomplete" : "all configured validators passed";
        if (!unknown) result.sources = std::move(edited.sources);
        return result;
    }

    std::vector<std::pair<std::string, RepairProvider>> providers_;
    std::vector<std::pair<std::string, RepairValidator>> validators_;
};

// Convenience provider: propose all diagnostic fix-its and each alternative
// individually. A suggestion without edits remains advice, not a repair.
inline RepairProvider diagnostic_fix_provider() {
    return [](const SourceManager&, const Diagnostic& diagnostic, std::size_t budget) {
        std::vector<RepairCandidate> out;
        auto add = [&](const FixIt& fixit, const std::string& id) {
            if (out.size() < budget) out.push_back({id, fixit, changed_bytes(fixit)});
        };
        for (std::size_t i = 0; i < diagnostic.fixes.size() && out.size() < budget; ++i)
            add(diagnostic.fixes[i], "fix:" + std::to_string(i));
        for (std::size_t i = 0; i < diagnostic.suggestions.size() && out.size() < budget; ++i)
            for (std::size_t j = 0; j < diagnostic.suggestions[i].alternatives.size() && out.size() < budget; ++j)
                add(diagnostic.suggestions[i].alternatives[j], "suggest:" + std::to_string(i) + ":" + std::to_string(j));
        return out;
    };
}
} // namespace firestone::diag
