#pragma once
#include "Diagnostic.hpp"
#include "RepairCandidate.hpp"
#include <sstream>

namespace firestone::diag {
inline const char* event_name(EventKind kind) {
    switch (kind) {
    case EventKind::Note: return "note";
    case EventKind::Branch: return "branch";
    case EventKind::Call: return "call";
    case EventKind::Return: return "return";
    case EventKind::Value: return "value";
    case EventKind::Failure: return "failure";
    }
    throw std::invalid_argument("invalid path event");
}
// Avoid raw terminal escapes or control characters in displayed source.
inline std::string display_text(std::string_view input) {
    std::string out;
    constexpr char hex[] = "0123456789abcdef";
    for (unsigned char c : input) {
        if (c < 32 || c == 127) {
            out += "\\x";
            out += hex[c >> 4]; out += hex[c & 15];
        } else out += static_cast<char>(c);
    }
    return out;
}
inline std::string render_location(const SourceManager& sources, const SourceSpan& span) {
    std::ostringstream stream;
    stream << display_text(span.file);
    if (sources.valid(span)) {
        auto location = sources.locate(span);
        stream << ':' << location.line << ':' << location.byte_column;
    } else stream << ":[bytes " << span.begin << ',' << span.end << ')';
    return stream.str();
}
namespace detail {
inline const char* rendered_applicability(Applicability value) {
    // Rejected repair candidates can still carry malformed proposals.
    return valid_applicability(value) ? applicability_name(value) : "invalid";
}
} // namespace detail

inline std::string render_text(const Diagnostic& diagnostic, const SourceManager& sources) {
    std::ostringstream stream;
    if (diagnostic.primary) stream << render_location(sources, *diagnostic.primary) << ": ";
    stream << severity_name(diagnostic.severity) << '[' << display_text(diagnostic.code) << "]: "
           << display_text(diagnostic.message) << '\n';
    if (diagnostic.primary && sources.valid(*diagnostic.primary)) {
        auto location = sources.locate(*diagnostic.primary);
        stream << "  | " << display_text(sources.file(diagnostic.primary->file).line(location.line)) << '\n';
    }
    auto info_line = [&](std::string_view kind, const Info& info) {
        stream << "  " << kind << ": " << display_text(info.message);
        if (info.span) stream << " (" << render_location(sources, *info.span) << ')';
        stream << '\n';
    };
    auto fix_line = [&](const FixIt& fixit, std::string_view indent) {
        stream << indent << "fix (" << detail::rendered_applicability(fixit.applicability) << "): "
               << display_text(fixit.explanation) << '\n';
        for (const auto& edit : fixit.edits) {
            stream << indent << "  ";
            if (detail::matches_edit_source(sources, edit))
                stream << render_location(sources, edit.span) << ' ';
            else
                stream << display_text(edit.span.file) << ':';
            stream << "[bytes " << edit.span.begin << ',' << edit.span.end << ") replace "
                   << display_text(edit.expected) << " with " << display_text(edit.replacement) << '\n';
        }
    };
    for (const auto& label : diagnostic.labels) info_line("label", {label.message, label.span});
    for (const auto& info : diagnostic.information) info_line("info", info);
    for (const auto& frame : diagnostic.provenance) info_line("origin " + display_text(frame.phase), frame.detail);
    for (const auto& event : diagnostic.path) info_line(event_name(event.kind), event.detail);
    for (const auto& fixit : diagnostic.fixes) fix_line(fixit, "  ");
    for (const auto& suggestion : diagnostic.suggestions) {
        info_line("suggest", {suggestion.explanation, {}});
        for (const auto& alternative : suggestion.alternatives) fix_line(alternative, "    ");
    }
    return stream.str();
}
inline std::string render_repair(const RepairEvaluation& evaluation) {
    std::ostringstream stream;
    stream << display_text(evaluation.candidate.id) << " [" << repair_state_name(evaluation.state) << "]: "
           << display_text(evaluation.explanation) << '\n';
    for (const auto& step : evaluation.validation) {
        const char* status = step.evidence.status == ValidationStatus::Pass ? "pass" :
                             step.evidence.status == ValidationStatus::Fail ? "fail" : "unknown";
        stream << "  " << display_text(step.name) << ": " << status << " (" << display_text(step.evidence.explanation) << ")\n";
    }
    return stream.str();
}
} // namespace firestone::diag
