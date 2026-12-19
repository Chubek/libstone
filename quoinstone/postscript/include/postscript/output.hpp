#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace quoinstone::postscript {

enum class PathOperation { move_to, line_to, curve_to, close_path };

struct PathSegment {
    PathOperation operation = PathOperation::move_to;
    // Device-space x/y pairs: one for a move or line, three for a cubic,
    // and none for a close. Unused elements are zero.
    std::array<double, 6> points{};
};

using RecordedPath = std::vector<PathSegment>;
enum class FillRule { nonzero, even_odd };

struct ClipIntersection {
    FillRule rule = FillRule::nonzero;
    RecordedPath path;
};

struct StrokeStyle {
    double width = 1;
    unsigned line_cap = 0;
    unsigned line_join = 0;
    double miter_limit = 10;
    std::vector<double> dash;
    double dash_offset = 0;
};

struct OpaqueOutputValue {
    std::string kind;
};

// Inspectable metadata. Strings may contain arbitrary bytes; PostScript names
// also use this representation. Opaque values cannot be executed or dereferenced.
struct RecordedValue {
    using Array = std::vector<RecordedValue>;
    using Object = std::map<std::string, RecordedValue, std::less<>>;
    std::variant<std::monostate, bool, std::int64_t, double, std::string,
                 Array, Object, OpaqueOutputValue> value;
};

enum class PaintOperation { fill, even_odd_fill, stroke, shading };

struct RecordedMark {
    PaintOperation operation = PaintOperation::fill;
    RecordedPath path;
    // Entries intersect one another and, when present, the initial page clip
    // [0, width] × [0, height]. An empty path in an entry clips everything.
    std::vector<ClipIntersection> clip;
    std::optional<std::array<double, 2>> page_clip_size;
    // PostScript order [a b c d tx ty]. Paths already include their
    // construction transforms; this is the CTM at paint time.
    std::array<double, 6> ctm{{1, 0, 0, 1, 0, 0}};
    std::string color_space;
    std::vector<double> color;
    StrokeStyle stroke;
    RecordedValue::Object details;
    // Device-space drawing operations for one tiling cell, when recorded.
    std::optional<std::vector<RecordedMark>> pattern_cell;
};

struct RecordedPage {
    double width_points = 612;
    double height_points = 792;
    double x_dpi = 72;
    double y_dpi = 72;
    std::vector<RecordedMark> marks;
    RecordedValue::Object metadata;
};

struct RasterPage {
    std::size_t width = 0;
    std::size_t height = 0;
    // Top row first, left to right, tightly packed RGBA8 with straight alpha.
    std::vector<std::uint8_t> rgba;
};

// Throws std::invalid_argument on zero dimensions, size overflow or a byte
// count other than width * height * 4.
void validate_raster_page(const RasterPage& page);

class Rasterizer {
public:
    virtual ~Rasterizer() = default;
    virtual RasterPage rasterize(const RecordedPage&) = 0;
};

class OutputSink {
public:
    virtual ~OutputSink() = default;
    virtual void write_page(const RecordedPage&) = 0;
};

// Collects copies of pages for later inspection or delivery. The page limit
// bounds the count, not the memory occupied by the page contents.
class PageCollector final : public OutputSink {
public:
    explicit PageCollector(std::size_t max_pages) : max_pages_(max_pages) {}

    // Throws std::length_error when the limit is reached, without changing
    // the collected pages.
    void write_page(const RecordedPage& page) override;
    const std::vector<RecordedPage>& pages() const noexcept { return pages_; }
    // Transfers all pages to the caller, leaving this collector empty.
    std::vector<RecordedPage> take_pages() noexcept;
    void clear() noexcept { pages_.clear(); }
    std::size_t max_pages() const noexcept { return max_pages_; }

private:
    std::size_t max_pages_;
    std::vector<RecordedPage> pages_;
};

// Decodes the bounded Runtime/output.lua page record. Throws
// std::invalid_argument if the record is malformed or exceeds format limits.
RecordedPage decode_recorded_page(std::string_view bytes);

} // namespace quoinstone::postscript
