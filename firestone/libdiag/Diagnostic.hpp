#pragma once
#include "Suggestion.hpp"
#include "DiagnosticPath.hpp"
#include "DiagnosticProvenance.hpp"

namespace firestone::diag {
using DiagnosticCode = std::string;
enum class Severity { Info, Note, Warning, Error, Fatal };
inline const char* severity_name(Severity s) {
    switch (s) {
    case Severity::Info: return "info";
    case Severity::Note: return "note";
    case Severity::Warning: return "warning";
    case Severity::Error: return "error";
    case Severity::Fatal: return "fatal";
    }
    throw std::invalid_argument("invalid severity");
}
inline const char* applicability_name(Applicability a) {
    switch (a) {
    case Applicability::Unspecified: return "unspecified";
    case Applicability::MaybeIncorrect: return "maybe-incorrect";
    case Applicability::HasPlaceholders: return "has-placeholders";
    case Applicability::MachineApplicable: return "machine-applicable";
    }
    throw std::invalid_argument("invalid applicability");
}
struct Diagnostic {
    DiagnosticCode code;
    Severity severity;
    std::string message;
    std::optional<SourceSpan> primary;
    std::vector<Label> labels;
    std::vector<Info> information;
    std::vector<Suggestion> suggestions;
    std::vector<FixIt> fixes;
    DiagnosticPath path;
    DiagnosticProvenance provenance;

    Diagnostic(DiagnosticCode code, Severity severity, std::string message,
               std::optional<SourceSpan> primary = {})
        : code(std::move(code)), severity(severity), message(std::move(message)), primary(std::move(primary)) {}
    Diagnostic& label(SourceSpan span, std::string message) {
        labels.push_back({std::move(span), std::move(message)}); return *this;
    }
    Diagnostic& info(Info item) { information.push_back(std::move(item)); return *this; }
    Diagnostic& suggest(Suggestion item) { suggestions.push_back(std::move(item)); return *this; }
    Diagnostic& fix(FixIt item) { fixes.push_back(std::move(item)); return *this; }
    Diagnostic& event(PathEvent item) { path.push_back(std::move(item)); return *this; }
    Diagnostic& origin(ProvenanceFrame item) { provenance.push_back(std::move(item)); return *this; }
    bool operator==(const Diagnostic& other) const {
        return std::tie(code, severity, message, primary, labels, information, suggestions, fixes, path, provenance) ==
               std::tie(other.code, other.severity, other.message, other.primary, other.labels, other.information,
                        other.suggestions, other.fixes, other.path, other.provenance);
    }
};
using Diagnostics = std::vector<Diagnostic>;
} // namespace firestone::diag
