#pragma once
#include "../Common.hpp"
#include "../../libsynth/ProgramRepair.hpp"

namespace firestone::repair {
namespace synthesis = ::libstone::firestone::synth;
// Optional C++20 layer. LibSynth meters candidate selection and preserves
// bounded evidence/status. A candidate is accepted only if all configured
// LibDiag validators pass. The original source is never edited.
inline synthesis::Outcome<diag::RepairCandidate> select_with_libsynth(
    const diag::SourceManager& sources, const diag::Diagnostic& diagnostic,
    std::span<const diag::RepairCandidate> patches, const diag::RepairEngine& engine,
    synthesis::Budget budget, diag::RepairLimits validation_limits = {}) {
    using Candidate = diag::RepairCandidate;
    auto apply = [&](const Candidate&, const Candidate& patch) -> std::optional<Candidate> {
        if (patch.id.empty() || patch.proposal.explanation.empty() || patch.proposal.edits.empty() ||
            !diag::valid_applicability(patch.proposal.applicability) ||
            patch.proposal.applicability == diag::Applicability::HasPlaceholders ||
            !diag::preview_fix(sources, patch.proposal)) return {};
        return patch;
    };
    auto validate = [&](const Candidate& candidate) {
        auto evaluation = engine.validate(sources, diagnostic, candidate, validation_limits);
        switch (evaluation.state) {
        case diag::RepairState::Validated: return synthesis::Verification::Accepted;
        case diag::RepairState::Rejected: return synthesis::Verification::Refuted;
        default: return synthesis::Verification::Undecided;
        }
    };
    auto hash = [](const Candidate& c) { return std::hash<std::string>{}(c.id); };
    auto equal = [](const Candidate& a, const Candidate& b) {
        return a.id == b.id && a.cost == b.cost && a.proposal == b.proposal;
    };
    return synthesis::repair::first(Candidate{}, patches, apply, validate,
                                    [](const Candidate& c) { return c.cost; }, budget, hash, equal);
}
} // namespace firestone::repair
