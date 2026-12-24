#pragma once
#include "Diagnostic.hpp"

namespace firestone::diag {
enum class ValidationStatus { Pass, Fail, Unknown };
enum class RepairState { Validated, Inconclusive, Unverified, Rejected };
struct ValidationEvidence {
    ValidationStatus status = ValidationStatus::Unknown;
    std::string explanation;
};
struct ValidationStep {
    std::string name;
    ValidationEvidence evidence;
};
struct RepairCandidate {
    std::string id;
    FixIt proposal;
    std::size_t cost = 0;
};
struct RepairEvaluation {
    RepairCandidate candidate;
    std::string provider;
    RepairState state = RepairState::Unverified;
    std::vector<EditError> edit_errors;
    std::vector<ValidationStep> validation;
    std::string explanation;
};
inline const char* repair_state_name(RepairState state) {
    switch (state) {
    case RepairState::Validated: return "validated";
    case RepairState::Inconclusive: return "inconclusive";
    case RepairState::Unverified: return "unverified";
    case RepairState::Rejected: return "rejected";
    }
    throw std::invalid_argument("invalid repair state");
}
} // namespace firestone::diag
