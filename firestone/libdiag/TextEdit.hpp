#pragma once
#include "SourceManager.hpp"
#include <optional>

namespace firestone::diag {
struct TextEdit {
    SourceSpan span;
    Revision revision = 0;
    std::string expected;
    std::string replacement;
    std::shared_ptr<const std::string> snapshot;
    bool operator==(const TextEdit& other) const {
        return std::tie(span, revision, expected, replacement) ==
               std::tie(other.span, other.revision, other.expected, other.replacement) &&
               (snapshot == other.snapshot || (snapshot && other.snapshot && *snapshot == *other.snapshot));
    }
};
using TextEdits = std::vector<TextEdit>;

inline TextEdit make_edit(const SourceManager& sources, SourceSpan span, std::string replacement) {
    auto expected = std::string(sources.slice(span));
    const auto& file = sources.file(span.file);
    return {std::move(span), file.revision(), std::move(expected), std::move(replacement), file.snapshot()};
}

// Treat insertions at either boundary of another edit as conflicting, as
// their ordering would be ambiguous. Adjacent nonempty replacements are OK.
inline bool edits_conflict(const SourceSpan& a, const SourceSpan& b) {
    if (a.file != b.file) return false;
    if (a.empty()) return b.begin <= a.begin && a.begin <= b.end;
    if (b.empty()) return a.begin <= b.begin && b.begin <= a.end;
    return a.overlaps(b);
}

struct EditError {
    enum class Code { InvalidSpan, StaleRevision, StaleSnapshot, ExpectedMismatch, Conflict, NoChange };
    Code code;
    std::size_t index;
    std::optional<std::size_t> conflicting_index;
};
struct EditResult {
    std::optional<SourceManager> sources;
    std::vector<EditError> errors;
    explicit operator bool() const { return sources.has_value(); }
};

// Validate against one unmodified input snapshot, then apply per file from
// back to front. On failure neither source nor partial edits are returned.
inline EditResult preview_edits(const SourceManager& sources, const TextEdits& edits) {
    EditResult out;
    using Code = EditError::Code;
    std::map<FileId, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < edits.size(); ++i) {
        const auto& edit = edits[i];
        if (!sources.valid(edit.span)) { out.errors.push_back({Code::InvalidSpan, i, {}}); continue; }
        if (sources.file(edit.span.file).revision() != edit.revision) {
            out.errors.push_back({Code::StaleRevision, i, {}}); continue;
        }
        if (!edit.snapshot || (edit.snapshot != sources.file(edit.span.file).snapshot() &&
            *edit.snapshot != sources.file(edit.span.file).text())) {
            out.errors.push_back({Code::StaleSnapshot, i, {}}); continue;
        }
        if (sources.slice(edit.span) != std::string_view(edit.expected)) {
            out.errors.push_back({Code::ExpectedMismatch, i, {}}); continue;
        }
        if (edit.expected == edit.replacement) {
            out.errors.push_back({Code::NoChange, i, {}}); continue;
        }
        groups[edit.span.file].push_back(i);
    }
    for (auto& group : groups) {
        auto& ids = group.second;
        std::sort(ids.begin(), ids.end(), [&](auto a, auto b) {
            return std::tie(edits[a].span.begin, edits[a].span.end, a) <
                   std::tie(edits[b].span.begin, edits[b].span.end, b);
        });
        // Track the preceding edit with the greatest end offset. Reporting
        // one witness per conflicting edit is sufficient to reject the set.
        if (ids.empty()) continue;
        auto active = ids.front();
        for (std::size_t n = 1; n < ids.size(); ++n) {
            auto current = ids[n];
            if (edits_conflict(edits[active].span, edits[current].span))
                out.errors.push_back({Code::Conflict, current, active});
            if (edits[current].span.end > edits[active].span.end) active = current;
        }
    }
    if (!out.errors.empty()) return out;
    SourceManager changed = sources;
    for (const auto& group : groups) {
        auto text = changed.file(group.first).text();
        for (auto it = group.second.rbegin(); it != group.second.rend(); ++it) {
            const auto& edit = edits[*it];
            text.replace(edit.span.begin, edit.span.end - edit.span.begin, edit.replacement);
        }
        if (text == sources.file(group.first).text()) {
            out.errors.push_back({Code::NoChange, group.second.front(), {}});
            return out;
        }
        changed.replace(group.first, std::move(text));
    }
    out.sources = std::move(changed);
    return out;
}
inline EditResult apply_edits(SourceManager& sources, const TextEdits& edits) {
    auto result = preview_edits(sources, edits);
    if (result) {
        SourceManager copy = *result.sources;
        sources.swap(copy);
    }
    return result;
}
} // namespace firestone::diag
