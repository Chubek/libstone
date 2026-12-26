#pragma once
#include "DiagnosticRenderer.hpp"
#include "RepairEngine.hpp"
#include <locale>

namespace firestone::diag {
namespace detail {
// JSON transport requires Unicode text. Reject malformed UTF-8 rather than
// silently replacing bytes (especially inside machine-applicable edits).
inline std::size_t utf8_sequence(std::string_view s, std::size_t i) {
    auto c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) return 1;
    std::size_t n = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (!n || n > s.size() - i) throw std::invalid_argument("JSON requires valid UTF-8");
    auto next = static_cast<unsigned char>(s[i + 1]);
    if ((c == 0xe0 && next < 0xa0) || (c == 0xed && next >= 0xa0) ||
        (c == 0xf0 && next < 0x90) || (c == 0xf4 && next > 0x8f))
        throw std::invalid_argument("JSON requires valid UTF-8");
    for (std::size_t p = 1; p < n; ++p)
        if ((static_cast<unsigned char>(s[i + p]) & 0xc0) != 0x80)
            throw std::invalid_argument("JSON requires valid UTF-8");
    return n;
}
inline void quote(std::ostream& out, std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    out << '"';
    for (std::size_t i = 0; i < text.size();) {
        auto c = static_cast<unsigned char>(text[i]);
        auto n = utf8_sequence(text, i);
        if (c == '"' || c == '\\') out << '\\' << static_cast<char>(c);
        else if (c < 32) out << "\\u00" << hex[c >> 4] << hex[c & 15];
        else out.write(text.data() + i, static_cast<std::streamsize>(n));
        i += n;
    }
    out << '"';
}
template<class Range, class Render>
inline void array(std::ostream& out, const Range& items, Render render) {
    out << '[';
    bool first = true;
    for (const auto& item : items) { if (!first) out << ','; first = false; render(item); }
    out << ']';
}
inline void span(std::ostream& out, const SourceManager& sources, const std::optional<SourceSpan>& location,
                 bool resolve_location = true) {
    if (!location) { out << "null"; return; }
    out << "{\"file\":"; quote(out, location->file);
    out << ",\"begin\":" << location->begin << ",\"end\":" << location->end;
    if (resolve_location && sources.valid(*location)) {
        auto loc = sources.locate(*location);
        out << ",\"line\":" << loc.line << ",\"byte_column\":" << loc.byte_column;
    }
    out << '}';
}
inline void information(std::ostream& out, const SourceManager& sources, const Info& info) {
    out << "{\"message\":"; quote(out, info.message);
    out << ",\"span\":"; span(out, sources, info.span); out << '}';
}
inline void fixit(std::ostream& out, const SourceManager& sources, const FixIt& fix) {
    out << "{\"explanation\":"; quote(out, fix.explanation);
    out << ",\"applicability\":"; quote(out, rendered_applicability(fix.applicability));
    out << ",\"edits\":";
    array(out, fix.edits, [&](const TextEdit& edit) {
        out << "{\"span\":"; span(out, sources, edit.span, matches_edit_source(sources, edit));
        out << ",\"revision\":" << edit.revision << ",\"expected\":"; quote(out, edit.expected);
        out << ",\"replacement\":"; quote(out, edit.replacement); out << '}';
    });
    out << '}';
}
} // namespace detail

inline std::string render_json(const Diagnostic& diagnostic, const SourceManager& sources) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "{\"code\":"; detail::quote(out, diagnostic.code);
    out << ",\"severity\":"; detail::quote(out, severity_name(diagnostic.severity));
    out << ",\"message\":"; detail::quote(out, diagnostic.message);
    out << ",\"primary\":"; detail::span(out, sources, diagnostic.primary);
    out << ",\"labels\":";
    detail::array(out, diagnostic.labels, [&](const Label& label) {
        detail::information(out, sources, {label.message, label.span});
    });
    out << ",\"information\":";
    detail::array(out, diagnostic.information, [&](const Info& info) { detail::information(out, sources, info); });
    out << ",\"fixes\":";
    detail::array(out, diagnostic.fixes, [&](const FixIt& fix) { detail::fixit(out, sources, fix); });
    out << ",\"suggestions\":";
    detail::array(out, diagnostic.suggestions, [&](const Suggestion& suggestion) {
        out << "{\"explanation\":"; detail::quote(out, suggestion.explanation);
        out << ",\"alternatives\":";
        detail::array(out, suggestion.alternatives, [&](const FixIt& fix) { detail::fixit(out, sources, fix); });
        out << '}';
    });
    out << ",\"path\":";
    detail::array(out, diagnostic.path, [&](const PathEvent& event) {
        out << "{\"kind\":"; detail::quote(out, event_name(event.kind));
        out << ",\"detail\":"; detail::information(out, sources, event.detail); out << '}';
    });
    out << ",\"provenance\":";
    detail::array(out, diagnostic.provenance, [&](const ProvenanceFrame& frame) {
        out << "{\"phase\":"; detail::quote(out, frame.phase);
        out << ",\"detail\":"; detail::information(out, sources, frame.detail); out << '}';
    });
    out << '}';
    return out.str();
}

inline std::string render_json(const RepairReport& report, const SourceManager& sources) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "{\"candidate_limit_reached\":" << (report.candidate_limit_reached ? "true" : "false")
        << ",\"validation_limit_reached\":" << (report.validation_limit_reached ? "true" : "false")
        << ",\"validation_calls\":" << report.validation_calls << ",\"provider_issues\":";
    detail::array(out, report.provider_issues, [&](const ProviderIssue& issue) {
        out << "{\"provider\":"; detail::quote(out, issue.provider);
        out << ",\"message\":"; detail::quote(out, issue.message); out << '}';
    });
    out << ",\"candidates\":";
    detail::array(out, report.candidates, [&](const RepairEvaluation& e) {
        out << "{\"id\":"; detail::quote(out, e.candidate.id);
        out << ",\"provider\":"; detail::quote(out, e.provider);
        out << ",\"state\":"; detail::quote(out, repair_state_name(e.state));
        out << ",\"cost\":" << e.candidate.cost << ",\"explanation\":"; detail::quote(out, e.explanation);
        out << ",\"proposal\":"; detail::fixit(out, sources, e.candidate.proposal);
        out << ",\"validation\":";
        detail::array(out, e.validation, [&](const ValidationStep& step) {
            out << "{\"name\":"; detail::quote(out, step.name);
            out << ",\"status\":"; detail::quote(out, step.evidence.status == ValidationStatus::Pass ? "pass" :
                step.evidence.status == ValidationStatus::Fail ? "fail" : "unknown");
            out << ",\"explanation\":"; detail::quote(out, step.evidence.explanation); out << '}';
        });
        out << ",\"edit_errors\":";
        detail::array(out, e.edit_errors, [&](const EditError& error) {
            out << "{\"code\":";
            using Code = EditError::Code;
            const char* code = "unknown";
            switch (error.code) {
            case Code::InvalidSpan: code = "invalid-span"; break;
            case Code::StaleRevision: code = "stale-revision"; break;
            case Code::StaleSnapshot: code = "stale-snapshot"; break;
            case Code::ExpectedMismatch: code = "expected-mismatch"; break;
            case Code::Conflict: code = "conflict"; break;
            case Code::NoChange: code = "no-change"; break;
            }
            detail::quote(out, code); out << ",\"index\":" << error.index << ",\"conflicting_index\":";
            if (error.conflicting_index) out << *error.conflicting_index; else out << "null";
            out << '}';
        });
        out << '}';
    });
    out << '}';
    return out.str();
}
} // namespace firestone::diag
