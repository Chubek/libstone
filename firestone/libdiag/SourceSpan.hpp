#pragma once
#include <cstddef>
#include <string>
#include <tuple>

namespace firestone::diag {
using FileId = std::string;

// Half-open byte offsets into a caller-owned source snapshot.
struct SourceSpan {
    FileId file;
    std::size_t begin = 0, end = 0;
    bool well_formed() const { return !file.empty() && begin <= end; }
    bool empty() const { return begin == end; }
    auto key() const { return std::tie(file, begin, end); }
    bool operator==(const SourceSpan& other) const { return key() == other.key(); }
    bool operator<(const SourceSpan& other) const { return key() < other.key(); }
    bool overlaps(const SourceSpan& other) const {
        return file == other.file && begin < end && other.begin < other.end &&
               begin < other.end && other.begin < end;
    }
};
struct SourceLocation {
    std::size_t line = 1, byte_column = 1;
    bool operator==(const SourceLocation& other) const {
        return line == other.line && byte_column == other.byte_column;
    }
};
} // namespace firestone::diag
