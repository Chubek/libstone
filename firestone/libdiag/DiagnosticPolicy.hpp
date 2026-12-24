#pragma once
#include "Diagnostic.hpp"

namespace firestone::diag {
struct DiagnosticPolicy {
    Severity minimum = Severity::Info;
    bool warnings_as_errors = false;
    bool deduplicate = true;
    std::size_t maximum_reports = 1000;
    // nullopt suppresses this code; otherwise remap its severity.
    std::map<DiagnosticCode, std::optional<Severity>> overrides;

    std::optional<Severity> classify(const Diagnostic& diagnostic) const {
        auto severity = diagnostic.severity;
        auto found = overrides.find(diagnostic.code);
        if (found != overrides.end()) {
            if (!found->second) return {};
            severity = *found->second;
        }
        if (warning_as_error(severity)) severity = Severity::Error;
        if (severity < minimum) return {};
        return severity;
    }
private:
    bool warning_as_error(Severity severity) const { return warnings_as_errors && severity == Severity::Warning; }
};
} // namespace firestone::diag
