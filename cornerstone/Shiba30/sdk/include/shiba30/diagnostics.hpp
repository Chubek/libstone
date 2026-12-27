#pragma once
#include <shiba30/source_manager.hpp>
namespace shiba30 {
struct edit {
    source_range range;
    string replacement;
};
enum class severity { note, warning, failure };
struct diagnostic {
    severity level;
    string code, message;
    source_range range;
    std::vector<edit> fixes{};
    string format(const source_manager &sm) const {
        auto p = sm.locate(range.file, range.begin);
        return range.file + ":" + std::to_string(p.line) + ":" + std::to_string(p.column) + ": " +
               (level == severity::failure   ? "error"
                : level == severity::warning ? "warning"
                                             : "note") +
               " [" + code + "] " + message;
    }
};
inline string apply_edits(const source_manager &sm, const string &file, std::vector<edit> edits) {
    auto result = sm.source(file);
    std::stable_sort(edits.begin(), edits.end(),
                     [](auto &a, auto &b) { return a.range.begin < b.range.begin; });
    size_t limit = result.size();
    for (auto i = edits.rbegin(); i != edits.rend(); ++i) {
        auto &r = i->range;
        if (r.file != file || r.begin > r.end || r.end > limit)
            throw error("invalid or overlapping edits");
        result.replace(r.begin, r.end - r.begin, i->replacement);
        limit = r.begin;
    }
    return result;
}
} // namespace shiba30
