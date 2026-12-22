#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace quoinstone::international {

enum class BaseDirection { left_to_right, right_to_left, automatic_ltr, automatic_rtl };

struct Boundary {
    std::size_t offset; // UTF-8 byte offset, absolute within the input
    bool mandatory;     // line-break rule status, not merely end of input
};

struct VisualRun {
    std::size_t start, length; // logical UTF-8 bytes, in visual run order
    unsigned level;           // odd is RTL, even is LTR
};

struct VisualLine {
    unsigned paragraph_level;
    std::vector<VisualRun> runs;
};

// A logical, contiguous style/object span. The index is returned unchanged.
struct LogicalSpan {
    std::size_t start, length, index;
};

struct VisualPart {
    std::size_t start, length, index;
    unsigned level;
};

struct VisualParts {
    unsigned paragraph_level;
    std::vector<VisualPart> parts; // left-to-right visual order
};

// Owns the text, ICU context and resolved paragraph state. ICU operations on the
// same instance must be serialized. Failures throw std::runtime_error.
// The instance is deliberately neither copyable nor movable.
class UnicodeText {
public:
    explicit UnicodeText(std::string text,
                         BaseDirection base = BaseDirection::automatic_ltr);
    ~UnicodeText();
    UnicodeText(const UnicodeText&) = delete;
    UnicodeText& operator=(const UnicodeText&) = delete;
    UnicodeText(UnicodeText&&) = delete;
    UnicodeText& operator=(UnicodeText&&) = delete;

    std::string_view text() const noexcept;
    std::vector<Boundary> line_breaks(const char* locale = nullptr) const;
    std::vector<std::size_t> grapheme_breaks(const char* locale = nullptr) const;

    // Call after line fitting. Ranges are scalar-aligned absolute byte ranges
    // and may not cross paragraph separators. Runs must be shaped in their
    // indicated direction; do not reverse bytes or interpret them as glyphs.
    VisualLine visual_line(std::size_t start, std::size_t length) const;

    // Intersect a fitted line with logical style spans. Spans must partition
    // the line in logical order and end on grapheme boundaries. A line must
    // not cross a mandatory line break. Offsets are absolute UTF-8 bytes.
    // Parts are in visual order; shape their logical text with level parity.
    VisualParts visual_parts(std::size_t start, std::size_t length,
                             const std::vector<LogicalSpan>& spans,
                             const char* locale = nullptr) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quoinstone::international
