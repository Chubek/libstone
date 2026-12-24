#pragma once
#include "Common.hpp"

namespace firestone::repair {
struct MinimizationResult {
    SearchStatus status = SearchStatus::Unknown;
    std::optional<diag::RepairCandidate> candidate;
    std::size_t validation_calls = 0;
    bool single_edit_minimal = false;
};

// Greedy deletion-based delta reduction over a concrete edit set. Revalidate
// after each removal; keep the last accepted nonempty subset. A complete final
// pass with only failures proves one-edit minimality, not global minimality.
inline MinimizationResult minimize_repair(const diag::SourceManager& sources, const diag::Diagnostic& diagnostic,
    diag::RepairCandidate candidate, const diag::RepairValidator& validate, std::size_t maximum_calls = 128) {
    if (!validate) throw std::invalid_argument("missing repair validator");
    MinimizationResult out;
    auto test = [&](const diag::RepairCandidate& current) -> diag::ValidationStatus {
        if (!consume(out.validation_calls, maximum_calls)) { out.status = SearchStatus::Limit; return diag::ValidationStatus::Unknown; }
        if (current.id.empty() || current.proposal.explanation.empty() || current.proposal.edits.empty() ||
            !diag::valid_applicability(current.proposal.applicability) || current.proposal.applicability == diag::Applicability::HasPlaceholders)
            return diag::ValidationStatus::Fail;
        auto preview = diag::preview_fix(sources, current.proposal);
        if (!preview) return diag::ValidationStatus::Fail;
        try {
            auto verdict = validate(sources, *preview.sources, diagnostic, current).status;
            return verdict == diag::ValidationStatus::Pass || verdict == diag::ValidationStatus::Fail ? verdict : diag::ValidationStatus::Unknown;
        } catch (...) { return diag::ValidationStatus::Unknown; }
    };
    auto initial = test(candidate);
    if (initial != diag::ValidationStatus::Pass) {
        if (out.status != SearchStatus::Limit) out.status = initial == diag::ValidationStatus::Fail ? SearchStatus::Exhausted : SearchStatus::Unknown;
        return out;
    }
    out.candidate = candidate;
    while (candidate.proposal.edits.size() > 1) {
        bool removed = false, unknown = false;
        for (std::size_t i = 0; i < candidate.proposal.edits.size(); ++i) {
            auto trial = candidate;
            trial.proposal.edits.erase(trial.proposal.edits.begin() + static_cast<std::ptrdiff_t>(i));
            // A minimized variant is a new uncertain proposal, not the
            // original producer's machine-applicable fix.
            trial.proposal.applicability = diag::Applicability::MaybeIncorrect;
            // Keep the original provider-assigned cost (not comparable to bytes).
            auto verdict = test(trial);
            if (out.status == SearchStatus::Limit) return out;
            if (verdict == diag::ValidationStatus::Pass) {
                candidate = std::move(trial); out.candidate = candidate; removed = true; break;
            }
            unknown |= verdict == diag::ValidationStatus::Unknown;
        }
        if (!removed) {
            out.single_edit_minimal = !unknown;
            out.status = unknown ? SearchStatus::Unknown : SearchStatus::Found;
            return out;
        }
    }
    out.single_edit_minimal = true;
    out.status = SearchStatus::Found;
    return out;
}
} // namespace firestone::repair
