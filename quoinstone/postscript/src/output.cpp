#include <postscript/output.hpp>

#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

namespace quoinstone::postscript {
namespace {

constexpr std::size_t max_page_bytes = 1024 * 1024;
constexpr unsigned max_entries = 65535;
constexpr unsigned max_mark_depth = 16;
constexpr unsigned max_value_depth = 24;
constexpr std::string_view magic = "QPS1";

[[noreturn]] void malformed(const char* reason) {
    throw std::invalid_argument(std::string("invalid recorded page: ") + reason);
}

class PageReader {
public:
    explicit PageReader(std::string_view bytes) : remaining_(bytes) {}

    RecordedPage page() {
        if (remaining_.size() > max_page_bytes) malformed("byte limit");
        if (take(magic.size()) != magic) malformed("header");

        RecordedPage page;
        page.width_points = positive_number();
        page.height_points = positive_number();
        page.x_dpi = positive_number();
        page.y_dpi = positive_number();
        page.marks = marks(0);
        page.metadata = object(0);
        if (!remaining_.empty()) malformed("trailing bytes");
        return page;
    }

private:
    std::string_view take(std::size_t size) {
        if (size > remaining_.size()) malformed("truncated record");
        const auto bytes = remaining_.substr(0, size);
        remaining_.remove_prefix(size);
        return bytes;
    }

    template<class Integer>
    Integer little_endian() {
        Integer value = 0;
        unsigned shift = 0;
        for (unsigned char byte : take(sizeof(Integer))) {
            value |= static_cast<Integer>(byte) << shift;
            shift += 8;
        }
        return value;
    }

    unsigned byte() { return static_cast<unsigned char>(take(1).front()); }

    bool flag() {
        const auto value = byte();
        if (value > 1) malformed("boolean flag");
        return value == 1;
    }

    std::size_t count(std::size_t min_entry_size) {
        const auto size = little_endian<std::uint32_t>();
        if (size > entries_left_) malformed("entry limit");
        if (size > remaining_.size() / min_entry_size) malformed("truncated list");
        entries_left_ -= size;
        return size;
    }

    double number() {
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559,
                      "recorded pages require IEEE 754 binary64");
        const auto bits = little_endian<std::uint64_t>();
        double number;
        std::memcpy(&number, &bits, sizeof(number));
        if (!std::isfinite(number)) malformed("non-finite number");
        return number;
    }

    double positive_number() {
        const auto value = number();
        if (value <= 0) malformed("non-positive page geometry");
        return value;
    }

    std::string string() {
        return std::string(take(little_endian<std::uint32_t>()));
    }

    std::vector<double> numbers() {
        const auto size = count(8);
        std::vector<double> values;
        values.reserve(size);
        for (std::size_t i = 0; i < size; ++i) values.push_back(number());
        return values;
    }

    RecordedPath path() {
        const auto size = count(1);
        RecordedPath path;
        path.reserve(size);
        for (std::size_t i = 0; i < size; ++i) {
            PathSegment segment;
            unsigned coordinates;
            switch (byte()) {
            case 0: segment.operation = PathOperation::move_to; coordinates = 2; break;
            case 1: segment.operation = PathOperation::line_to; coordinates = 2; break;
            case 2: segment.operation = PathOperation::curve_to; coordinates = 6; break;
            case 3: segment.operation = PathOperation::close_path; coordinates = 0; break;
            default: malformed("path operation");
            }
            if (i == 0 && segment.operation != PathOperation::move_to)
                malformed("path without an initial move");
            for (unsigned j = 0; j < coordinates; ++j) segment.points[j] = number();
            path.push_back(segment);
        }
        return path;
    }

    RecordedValue::Object object(unsigned depth) {
        const auto size = count(5); // Four bytes of key length and one value tag.
        RecordedValue::Object fields;
        for (std::size_t i = 0; i < size; ++i) {
            auto key = string();
            auto entry = value(depth);
            if (!fields.emplace(std::move(key), std::move(entry)).second)
                malformed("duplicate metadata key");
        }
        return fields;
    }

    RecordedValue value(unsigned depth) {
        if (depth > max_value_depth) malformed("metadata depth");
        switch (byte()) {
        case 0: return {};
        case 1: return {false};
        case 2: return {true};
        case 3: {
            const auto bits = little_endian<std::uint64_t>();
            if (bits <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                return {static_cast<std::int64_t>(bits)};
            return {-1 - static_cast<std::int64_t>(~bits)};
        }
        case 4: return {number()};
        case 5: return {string()};
        case 6: {
            const auto size = count(1);
            RecordedValue::Array array;
            array.reserve(size);
            for (std::size_t i = 0; i < size; ++i) array.push_back(value(depth + 1));
            return {std::move(array)};
        }
        case 7: return {object(depth + 1)};
        case 8: return {OpaqueOutputValue{string()}};
        default: malformed("metadata type");
        }
    }

    RecordedMark mark(unsigned depth) {
        RecordedMark mark;
        switch (byte()) {
        case 0: mark.operation = PaintOperation::fill; break;
        case 1: mark.operation = PaintOperation::even_odd_fill; break;
        case 2: mark.operation = PaintOperation::stroke; break;
        case 3: mark.operation = PaintOperation::shading; break;
        default: malformed("paint operation");
        }
        for (auto& coefficient : mark.ctm) coefficient = number();
        if (flag()) mark.page_clip_size = std::array<double, 2>{positive_number(), positive_number()};
        const auto clips = count(5);
        mark.clip.reserve(clips);
        for (std::size_t i = 0; i < clips; ++i)
            mark.clip.push_back({flag() ? FillRule::even_odd : FillRule::nonzero, path()});
        mark.path = path();
        mark.color_space = string();
        mark.color = numbers();
        if (mark.color_space.empty() ||
            (mark.color_space == "DeviceGray" && mark.color.size() != 1) ||
            (mark.color_space == "DeviceRGB" && mark.color.size() != 3) ||
            (mark.color_space == "DeviceCMYK" && mark.color.size() != 4))
            malformed("color space or components");
        mark.stroke.width = number();
        mark.stroke.line_cap = byte();
        mark.stroke.line_join = byte();
        mark.stroke.miter_limit = number();
        if (mark.stroke.line_cap > 2 || mark.stroke.line_join > 2 || mark.stroke.miter_limit < 1)
            malformed("stroke parameters");
        mark.stroke.dash_offset = number();
        mark.stroke.dash = numbers();
        bool positive_dash = false;
        for (const auto dash : mark.stroke.dash) {
            if (dash < 0) malformed("dash element");
            positive_dash = positive_dash || dash > 0;
        }
        if (!mark.stroke.dash.empty() && !positive_dash) malformed("zero dash pattern");
        mark.details = object(0);
        if (mark.operation == PaintOperation::shading) {
            const auto shading = mark.details.find("shading");
            if (shading == mark.details.end() ||
                !std::holds_alternative<RecordedValue::Object>(shading->second.value))
                malformed("missing shading details");
        }
        if (flag()) mark.pattern_cell = marks(depth + 1);
        return mark;
    }

    std::vector<RecordedMark> marks(unsigned depth) {
        if (depth > max_mark_depth) malformed("pattern cell depth");
        const auto size = count(102); // Minimum mark size, including a one-byte color-space name.
        std::vector<RecordedMark> marks;
        marks.reserve(size);
        for (std::size_t i = 0; i < size; ++i) marks.push_back(mark(depth));
        return marks;
    }

    std::string_view remaining_;
    std::size_t entries_left_ = max_entries;
};

} // namespace

RecordedPage decode_recorded_page(std::string_view bytes) {
    return PageReader(bytes).page();
}

void validate_raster_page(const RasterPage& page) {
    constexpr std::size_t bytes_per_pixel = 4;
    if (page.width == 0 || page.height == 0 ||
        page.width > std::numeric_limits<std::size_t>::max() / bytes_per_pixel / page.height ||
        page.rgba.size() != page.width * page.height * bytes_per_pixel)
        throw std::invalid_argument("invalid RGBA8 raster page dimensions or byte count");
}

void PageCollector::write_page(const RecordedPage& page) {
    if (pages_.size() >= max_pages_)
        throw std::length_error("recorded page limit reached");
    pages_.push_back(page);
}

std::vector<RecordedPage> PageCollector::take_pages() noexcept {
    std::vector<RecordedPage> pages;
    pages.swap(pages_);
    return pages;
}

} // namespace quoinstone::postscript
