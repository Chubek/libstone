#pragma once
#include "TextEdit.hpp"

namespace firestone::diag {
enum class Applicability { Unspecified, MaybeIncorrect, HasPlaceholders, MachineApplicable };
inline bool valid_applicability(Applicability value) {
    switch (value) {
    case Applicability::Unspecified: case Applicability::MaybeIncorrect:
    case Applicability::HasPlaceholders: case Applicability::MachineApplicable: return true;
    }
    return false;
}
struct FixIt {
    std::string explanation;
    TextEdits edits;
    Applicability applicability = Applicability::Unspecified;
    bool operator==(const FixIt& other) const {
        return std::tie(explanation, edits, applicability) ==
               std::tie(other.explanation, other.edits, other.applicability);
    }
};
inline FixIt fix(std::string explanation, TextEdits edits,
                 Applicability applicability = Applicability::Unspecified) {
    if (explanation.empty() || edits.empty() || !valid_applicability(applicability)) throw std::invalid_argument("fix requires explanation and edits");
    return {std::move(explanation), std::move(edits), applicability};
}
inline EditResult preview_fix(const SourceManager& sources, const FixIt& candidate) {
    if (candidate.edits.empty() || candidate.explanation.empty() || !valid_applicability(candidate.applicability))
        throw std::invalid_argument("invalid fix");
    return preview_edits(sources, candidate.edits);
}
// Uncertain edits require an explicit caller choice. Placeholders are never
// applied by this interface; callers must first turn them into real edits.
inline EditResult apply_fix(SourceManager& sources, const FixIt& candidate, bool allow_uncertain = false) {
    if (candidate.edits.empty() || candidate.explanation.empty() || !valid_applicability(candidate.applicability) ||
        candidate.applicability == Applicability::HasPlaceholders ||
        (!allow_uncertain && candidate.applicability != Applicability::MachineApplicable))
        throw std::invalid_argument("fix is not applicable under the chosen policy");
    return apply_edits(sources, candidate.edits);
}
} // namespace firestone::diag
