#pragma once
#include "diagnostic.hpp"
#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
namespace ccamr {
/// @implstring A `SourceFile` owns the bytes of one chunk plus a lazily built
/// line index. Offsets are byte offsets into `bytes()`; lines and columns are
/// 1-based and byte-oriented so lexer spans always agree with source text.
/// Newline sequences follow Lua: LF, CR, CRLF and LFCR each count as one line
/// break, which keeps diagnostics identical to the reference implementation.
class SourceFile {
public:
    SourceFile() = default;
    explicit SourceFile(std::string name, std::string bytes)
        : name_(std::move(name)), bytes_(std::move(bytes)) {}

    static SourceFile from_string(std::string_view name, std::string bytes) {
        return SourceFile(std::string(name), std::move(bytes));
    }

    const std::string& name() const noexcept { return name_; }
    const std::string& bytes() const noexcept { return bytes_; }
    std::string_view text() const noexcept { return bytes_; }
    std::size_t size() const noexcept { return bytes_.size(); }
    bool empty() const noexcept { return bytes_.empty(); }

    /// Byte offsets of the first character of each line, index 0 is line 1.
    const std::vector<std::size_t>& line_starts() const {
        if (!lines_valid_) { build_lines(); lines_valid_ = true; }
        return line_starts_;
    }
    std::size_t line_count() const { return line_starts().size(); }

    /// Offset -> 1-based line/column. Offsets past the end clamp to the end;
    /// an offset inside a CRLF pair reports the column of the newline start.
    Position position_at(std::size_t offset) const {
        const auto& starts = line_starts();
        if (offset > bytes_.size()) offset = bytes_.size();
        auto it = std::upper_bound(starts.begin(), starts.end(), offset);
        std::size_t index = static_cast<std::size_t>(it - starts.begin());
        if (index == 0) index = 1;
        const std::size_t line_start = starts[index - 1];
        Position p;
        p.offset = offset;
        p.line = index;
        p.column = offset - line_start + 1;
        return p;
    }

    Span span(std::size_t begin, std::size_t end) const {
        if (end < begin) std::swap(begin, end);
        return Span{position_at(begin), position_at(end)};
    }

    /// Exact text of a 1-based line, without its line break. Out-of-range
    /// lines yield an empty view. `line_number` 0 is treated as line 1.
    std::string_view line(std::size_t line_number) const {
        const auto& starts = line_starts();
        if (starts.empty()) return std::string_view();
        if (line_number < 1) line_number = 1;
        if (line_number > starts.size()) return std::string_view();
        const std::size_t begin = starts[line_number - 1];
        std::size_t end = (line_number < starts.size()) ? starts[line_number] : bytes_.size();
        // Trim the line break, which may be one or two bytes.
        while (end > begin && (bytes_[end - 1] == '\n' || bytes_[end - 1] == '\r')) --end;
        return std::string_view(bytes_.data() + begin, end - begin);
    }

    /// Exact text of the line containing `offset` (1-based line of that byte).
    std::string_view line_of(std::size_t offset) const { return line(position_at(offset).line); }

    /// Render `name:line:column: message` followed by the source line and a
    /// caret run under the span. Multi-line spans are marked on their first
    /// line and annotated with the end position. Tabs are kept verbatim so the
    /// caret column stays byte-aligned with the shown text.
    std::string render(Span where, std::string_view message, std::string_view label = {}) const {
        std::string out;
        out += name_.empty() ? std::string("<source>") : name_;
        out += ':';
        out += std::to_string(where.begin.line);
        out += ':';
        out += std::to_string(where.begin.column);
        out += ": ";
        out += message;
        if (!label.empty()) { out += " ["; out += label; out += ']'; }
        out += '\n';
        append_snippet(out, where);
        return out;
    }

    std::string render(const Error& error) const { return render(error.where(), error.what()); }

private:
    void build_lines() const {
        line_starts_.clear();
        line_starts_.push_back(0);
        const std::size_t n = bytes_.size();
        for (std::size_t i = 0; i < n;) {
            const char c = bytes_[i];
            if (c != '\n' && c != '\r') { ++i; continue; }
            std::size_t next = i + 1;
            if (next < n && (bytes_[next] == '\n' || bytes_[next] == '\r') && bytes_[next] != c) ++next;
            line_starts_.push_back(next);
            i = next;
        }
    }

    void append_snippet(std::string& out, Span where) const {
        const std::size_t line_number = where.begin.line < 1 ? 1 : where.begin.line;
        const std::string_view body = line(line_number);
        if (where.begin.line > line_count()) return;
        out.append(body.data(), body.size());
        out += '\n';
        std::size_t column = where.begin.column < 1 ? 1 : where.begin.column - 1;
        if (column > body.size()) column = body.size();
        out.append(column, ' ');
        std::size_t width = 1;
        if (where.end.line == where.begin.line && where.end.column > where.begin.column)
            width = where.end.column - where.begin.column;
        if (width > body.size() - column) width = body.size() - column;
        if (width < 1) width = 1;
        out.append(width, '^');
        if (where.end.line != where.begin.line) {
            out += " ... (to line ";
            out += std::to_string(where.end.line);
            out += ':';
            out += std::to_string(where.end.column);
            out += ')';
        }
        out += '\n';
    }

    std::string name_;
    std::string bytes_;
    mutable std::vector<std::size_t> line_starts_;
    mutable bool lines_valid_ = false;
};
}
