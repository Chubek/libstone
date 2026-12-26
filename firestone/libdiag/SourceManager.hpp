#pragma once
#include "SourceSpan.hpp"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace firestone::diag {
using Revision = std::uint64_t;

class SourceFile {
public:
    SourceFile(std::string text, Revision revision)
        : text_(std::make_shared<const std::string>(std::move(text))),
          revision_(revision), starts_(index_lines(*text_)) {}
    bool matches_snapshot(const std::shared_ptr<const std::string>& snapshot) const {
        return snapshot && (snapshot == text_ || *snapshot == *text_);
    }
    const std::string& text() const { return *text_; }
    std::shared_ptr<const std::string> snapshot() const { return text_; }
    Revision revision() const { return revision_; }
    std::size_t line_count() const { return starts_->size(); }
    SourceLocation locate(std::size_t offset) const {
        if (offset > text_->size()) throw std::out_of_range("source offset");
        const auto it = std::upper_bound(starts_->begin(), starts_->end(), offset);
        auto line = static_cast<std::size_t>(it - starts_->begin());
        return {line, offset - (*starts_)[line - 1] + 1};
    }
    // One-based lines; line terminators (LF or CRLF) are not returned.
    std::string_view line(std::size_t number) const {
        if (!number || number > starts_->size()) throw std::out_of_range("source line");
        auto begin = (*starts_)[number - 1];
        auto end = number < starts_->size() ? (*starts_)[number] : text_->size();
        if (end > begin && (*text_)[end - 1] == '\n') {
            --end;
            if (end > begin && (*text_)[end - 1] == '\r') --end;
        }
        return std::string_view(*text_).substr(begin, end - begin);
    }
private:
    static std::shared_ptr<const std::vector<std::size_t>> index_lines(std::string_view text) {
        auto starts = std::make_shared<std::vector<std::size_t>>(1, 0);
        for (std::size_t i = 0; i < text.size(); ++i)
            if (text[i] == '\n') starts->push_back(i + 1);
        return starts;
    }

    std::shared_ptr<const std::string> text_;
    Revision revision_;
    std::shared_ptr<const std::vector<std::size_t>> starts_;
};

// In-memory buffers only. No path is opened, canonicalized or written to disk.
class SourceManager {
public:
    void add(FileId id, std::string text) {
        if (id.empty() || contains(id)) throw std::invalid_argument("invalid or duplicate source identity");
        files_.emplace(std::move(id), SourceFile(std::move(text), 1));
    }
    void replace(const FileId& id, std::string text) {
        const auto revision = file(id).revision();
        if (revision == std::numeric_limits<Revision>::max()) throw std::overflow_error("source revision exhausted");
        files_.at(id) = SourceFile(std::move(text), revision + 1);
    }
    void swap(SourceManager& other) noexcept { files_.swap(other.files_); }
    bool contains(const FileId& id) const { return files_.count(id) != 0; }
    const SourceFile& file(const FileId& id) const { return files_.at(id); }
    const std::map<FileId, SourceFile>& files() const { return files_; }
    bool valid(const SourceSpan& span) const {
        auto f = files_.find(span.file);
        return span.well_formed() && f != files_.end() && span.end <= f->second.text().size();
    }
    std::string_view slice(const SourceSpan& span) const {
        if (!valid(span)) throw std::out_of_range("invalid source span");
        return std::string_view(file(span.file).text()).substr(span.begin, span.end - span.begin);
    }
    SourceLocation locate(const SourceSpan& span) const {
        if (!valid(span)) throw std::out_of_range("invalid source span");
        return file(span.file).locate(span.begin);
    }
private:
    std::map<FileId, SourceFile> files_;
};
} // namespace firestone::diag
