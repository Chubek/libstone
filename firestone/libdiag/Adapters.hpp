#pragma once
#include "Diagnostic.hpp"
#include "../libfront/Common.hpp"
#include "../libir/Common.hpp"
#include "../liblr/DiagnosticsCore.hpp"
#include <functional>

namespace firestone::diag {
inline Diagnostic from_front(const front::Diagnostic& diagnostic, DiagnosticCode code = "front.error",
                             Severity severity = Severity::Error) {
    std::optional<SourceSpan> span;
    if (!diagnostic.span.file.empty())
        span = SourceSpan{diagnostic.span.file, diagnostic.span.begin, diagnostic.span.end};
    return {std::move(code), severity, diagnostic.message, std::move(span)};
}
using IRSourceResolver = std::function<std::optional<SourceSpan>(ir::NodeId, std::size_t)>;
inline Diagnostic from_ir(const ir::Diagnostic& diagnostic, IRSourceResolver resolve = {},
                          Severity severity = Severity::Error) {
    std::optional<SourceSpan> span;
    if (resolve) span = resolve(diagnostic.node, diagnostic.instruction);
    Diagnostic out{diagnostic.code, severity, diagnostic.message, span};
    if (diagnostic.node != ir::invalid_id)
        out.info(info("IR node " + std::to_string(diagnostic.node)));
    if (diagnostic.instruction != ir::invalid_id)
        out.info(info("IR instruction " + std::to_string(diagnostic.instruction)));
    return out;
}
// Parser recovery is not a source edit by default. Byte patches are only
// offered against a matching source snapshot; token patches require a caller's
// token-to-source mapping. Silent patches produce no user-visible diagnostic,
// including legacy patch-only actions without a message or suggestion.
inline std::optional<Diagnostic> from_lr(const lr::LRDiagState& state, const lr::LRDiagAction& action,
                                         const SourceManager& sources, const FileId& file) {
    using S = lr::LRDiagSeverity;
    if (action.severity == S::silent_patch ||
        (action.severity == S::patch && action.message.empty() && action.suggestion.empty())) return {};
    Severity severity = action.severity == S::error ? Severity::Error :
                        action.severity == S::warning ? Severity::Warning : Severity::Info;
    const bool matching = sources.contains(file) &&
        std::string_view(sources.file(file).text()) == state.source;
    std::optional<SourceSpan> span;
    SourceSpan raw{file, state.byteBegin, state.byteEnd};
    if (matching && sources.valid(raw)) span = raw;
    Diagnostic out{state.phase == lr::LRDiagPhase::lexical ? "lr.lexical" : "lr.syntax",
                   severity, action.message.empty() ? "parser recovery" : action.message, span};
    if (!action.suggestion.empty()) out.suggest(suggest(action.suggestion));
    if (action.patch && action.severity != S::error) {
        if (auto bytes = std::get_if<lr::LRBytePatch>(&*action.patch)) {
            SourceSpan target{file, bytes->begin, bytes->end};
            if (matching && sources.valid(target) && sources.slice(target) != bytes->replacement)
                out.fix(fix("possible parser repair", {make_edit(sources, target, bytes->replacement)},
                            Applicability::MaybeIncorrect));
            else out.info(info("parser patch cannot be mapped to this source snapshot"));
        } else out.info(info("token recovery requires source mapping before suggesting edits"));
    }
    return out;
}
} // namespace firestone::diag
