#include <quoinstone/svg.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// NanoSVG is private to the import adapter. Do not export its parser symbols.
#define NANOSVG_CPLUSPLUS
#define NANOSVG_ALL_COLOR_KEYWORDS
#define NANOSVG_IMPLEMENTATION
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
namespace quoinstone::graphics {
namespace {
namespace svg_detail {
#include <nanosvg.h>
}

using namespace svg_detail;
using TextView = std::string_view;
using Attributes = std::vector<std::pair<TextView, TextView>>;

[[noreturn]] void invalid(TextView message) {
    throw std::invalid_argument("SVG: " + std::string(message));
}

[[noreturn]] void unsupported(TextView feature) {
    invalid("unsupported " + std::string(feature));
}

bool one_of(TextView value, std::initializer_list<TextView> choices) {
    return std::find(choices.begin(), choices.end(), value) != choices.end();
}

bool space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z'); }

TextView trim(TextView text) {
    while (!text.empty() && space(text.front())) text.remove_prefix(1);
    while (!text.empty() && space(text.back())) text.remove_suffix(1);
    return text;
}

bool take(TextView& text, TextView prefix) {
    if (!text.starts_with(prefix)) return false;
    text.remove_prefix(prefix.size());
    return true;
}

TextView name(TextView& text) {
    const auto count = std::find_if_not(text.begin(), text.end(), [](char c) {
        return letter(c) || digit(c) || c == '_' || c == ':' || c == '-' || c == '.';
    }) - text.begin();
    if (!count || !(letter(text.front()) || text.front() == '_')) invalid("expected an XML name");
    const auto result = text.substr(0, count);
    text.remove_prefix(count);
    return result;
}

double number(TextView& text) {
    const auto input = text;
    take(text, "+");
    if (text.empty()) invalid("missing number");
    double value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || !std::isfinite(value) ||
        std::abs(value) > Drawing::max_coordinate)
        invalid("invalid or out-of-range number");
    text.remove_prefix(result.ptr - text.data());
    // The vendored parser uses signed 64-bit accumulators for decimal digits.
    const auto parsed = input.substr(0, input.size() - text.size());
    if (parsed.size() > 18 || parsed.starts_with("+-"))
        invalid("unsupported number precision");
    return value;
}

double length(TextView value) {
    const auto amount = number(value);
    if (value.empty() || value == "px") return amount;
    if (value == "in") return amount * 96;
    if (value == "pt") return amount * (96.0 / 72);
    if (value == "pc") return amount * 16;
    if (value == "cm") return amount * (96.0 / 2.54);
    if (value == "mm") return amount * (96.0 / 25.4);
    unsupported("length unit '" + std::string(value) + "'");
}

void separator(TextView& text) {
    text = trim(text);
    if (take(text, ",")) {
        text = trim(text);
        if (text.empty()) invalid("missing value after comma");
    }
}

void validate_arc(const double* args, Point start, Point end) {
    const auto rx = args[0], ry = args[1];
    if (rx < 0 || ry < 0) invalid("negative path arc radius");
    if (rx == 0 || ry == 0) return; // SVG specifies a line for a zero radius.
    if (rx < 1e-6 || ry < 1e-6) unsupported("path arc radius below NanoSVG precision");

    // NanoSVG squares float products of the adjusted radii and rotated
    // offsets. Keep these intermediates finite before it computes its
    // subdivision count from them.
    const auto radians = args[2] * std::numbers::pi / 180;
    const auto dx = (start.x - end.x) / 2, dy = (start.y - end.y) / 2;
    const auto x = std::cos(radians) * dx + std::sin(radians) * dy;
    const auto y = -std::sin(radians) * dx + std::cos(radians) * dy;
    const auto factor = std::max(1.0, std::hypot(x / rx, y / ry));
    if (std::max({rx * ry * factor * factor, rx * std::abs(y) * factor,
                  ry * std::abs(x) * factor}) > 1e18)
        unsupported("path arc outside NanoSVG precision range");
}

void validate_path(TextView data) {
    // NanoSVG is deliberately fault tolerant. Check arity so a bad command
    // can't silently truncate or change an otherwise valid path.
    char command = 0;
    char previous = 0;
    bool first = true;
    Point current, start;
    data = trim(data);
    while (!data.empty()) {
        if (letter(data.front())) {
            command = data.front();
            data.remove_prefix(1);
        }
        const auto upper = static_cast<char>(command >= 'a' && command <= 'z'
                                                  ? command - 'a' + 'A' : command);
        if (first && upper != 'M') invalid("path must start with a move");
        first = false;
        if (upper == 'Z') {
            command = 0;
            previous = 'Z';
            current = start;
            data = trim(data);
            continue;
        }
        const int arity = nsvg__getArgsPerElement(command);
        if (arity < 1) invalid("unknown path command");
        if ((upper == 'S' && (previous == 'Q' || previous == 'T')) ||
            (upper == 'T' && (previous == 'C' || previous == 'S')))
            unsupported("smooth path command following a different curve type");
        double args[7]{};
        for (int i = 0; i < arity; ++i) {
            if (i == 0) data = trim(data);
            else separator(data);
            if (upper == 'A' && (i == 3 || i == 4)) {
                if (!take(data, "0") && !take(data, "1")) invalid("invalid path arc flag");
            } else args[i] = number(data);
        }
        const bool relative = command != upper;
        const auto initial = current;
        if (upper != 'V') current.x = (relative ? current.x : 0) + args[std::max(0, arity - 2)];
        if (upper != 'H') current.y = (relative ? current.y : 0) + args[arity - 1];
        if (std::abs(current.x) > Drawing::max_coordinate || std::abs(current.y) > Drawing::max_coordinate)
            invalid("path endpoint outside supported range");
        if (upper == 'A') validate_arc(args, initial, current);
        if (upper == 'M') start = current;
        previous = upper;
        if (upper == 'M') command = command == 'm' ? 'l' : 'L';
        const bool comma = trim(data).starts_with(",");
        separator(data);
        if (comma && letter(data.front())) invalid("unexpected comma before path command");
    }
}

void validate_transform(TextView value) {
    while (!value.empty()) {
        const auto function = name(value);
        value = trim(value);
        if (!take(value, "(")) invalid("expected '(' after transform name");
        const auto end = value.find(')');
        if (end == value.npos) invalid("unterminated transform");
        auto args = trim(value.substr(0, end));
        unsigned count = 0;
        while (!args.empty()) {
            number(args);
            ++count;
            separator(args);
        }
        if (!((function == "matrix" && count == 6) ||
              (one_of(function, {"translate", "scale"}) && (count == 1 || count == 2)) ||
              (function == "rotate" && (count == 1 || count == 3)) ||
              (one_of(function, {"skewX", "skewY"}) && count == 1)))
            invalid("invalid transform '" + std::string(function) + "'");
        value.remove_prefix(end + 1);
        separator(value);
    }
}

std::string paint_value(TextView value) {
    std::string lower(value);
    for (auto& c : lower) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    value = lower;
    if (value == "none") return lower;
    if (value == "rebeccapurple") return "#663399";
    if (take(value, "#") && (value.size() == 3 || value.size() == 6) &&
        std::all_of(value.begin(), value.end(), [](char c) {
            return digit(c) || (c >= 'a' && c <= 'f');
        }))
        return lower;
    for (const auto& entry : nsvg__colors) if (value == entry.name) return lower;
    if (take(value, "rgb(") && value.ends_with(")")) {
        value.remove_suffix(1);
        for (int i = 0; i < 3; ++i) {
            value = trim(value);
            const auto digits = std::find_if_not(value.begin(), value.end(), digit) - value.begin();
            auto channel = value.substr(0, digits);
            if (digits < 1 || digits > 3 || number(channel) > 255) invalid("invalid integer RGB paint");
            value.remove_prefix(digits);
            value = trim(value);
            if (i < 2 && !take(value, ",")) unsupported("RGB paint syntax");
        }
        if (value.empty()) return lower;
    }
    unsupported("paint value '" + std::string(lower) + "'");
}

void attribute(std::string& tag, TextView key, TextView value) {
    tag += ' ';
    tag += key;
    tag += "=\"";
    tag += value;
    tag += '"';
}

void presentation(std::string& tag, TextView element, TextView key, TextView value) {
    if (key == "fill" || key == "stroke") {
        attribute(tag, key, paint_value(value));
        return;
    }
    if (one_of(key, {"opacity", "fill-opacity", "stroke-opacity"})) {
        auto rest = value;
        const auto opacity = number(rest);
        if (!((rest.empty() && opacity == 1) || (rest == "%" && opacity == 100)))
            unsupported(key);
        return;
    }
    if (key == "stroke-dashoffset") {
        auto rest = value;
        if (number(rest) != 0 || !rest.empty()) unsupported(key);
        return;
    }
    if (key == "stroke-miterlimit") {
        auto rest = value;
        if (number(rest) < 1 || !rest.empty()) invalid("invalid stroke miter limit");
    } else if (key == "stroke-width") {
        if (length(value) < 0) invalid("negative stroke width");
    } else if (key == "transform" && element != "svg") {
        validate_transform(value);
    } else if (!((key == "fill-rule" && one_of(value, {"nonzero", "evenodd"})) ||
                 (key == "stroke-linecap" && value == "butt") ||
                 (key == "stroke-linejoin" && value == "miter") ||
                 (key == "stroke-dasharray" && value == "none") ||
                 (key == "display" && one_of(value, {"inline", "none"})) ||
                 (key == "paint-order" && one_of(value, {
                     "normal", "fill", "fill stroke markers", "fill markers stroke",
                     "stroke", "stroke fill markers", "stroke markers fill",
                     "markers fill stroke", "markers stroke fill"})))) {
        unsupported("attribute or style '" + std::string(key) + "'");
    }
    if (key == "paint-order" && value == "stroke") value = "stroke fill markers";
    if (key == "paint-order" && value == "fill") value = "normal";
    attribute(tag, key, value);
}

void inline_style(Attributes& attributes, TextView style) {
    while (!trim(style).empty()) {
        const auto semicolon = style.find(';');
        const auto declaration = trim(style.substr(0, semicolon));
        if (!declaration.empty()) {
            const auto colon = declaration.find(':');
            if (colon == declaration.npos) invalid("invalid inline style");
            const auto key = trim(declaration.substr(0, colon));
            const auto value = trim(declaration.substr(colon + 1));
            if (key == "transform") unsupported("CSS transform; use the SVG transform attribute");
            const auto previous = std::find_if(attributes.begin(), attributes.end(),
                                               [&](const auto& pair) { return pair.first == key; });
            if (previous != attributes.end()) previous->second = value;
            else attributes.emplace_back(key, value);
        }
        if (semicolon == style.npos) break;
        style.remove_prefix(semicolon + 1);
    }
}

bool shape(TextView element) {
    return one_of(element, {"path", "rect", "circle", "ellipse", "line", "polygon", "polyline"});
}

bool geometry_length(TextView element, TextView key) {
    return (element == "rect" && one_of(key, {"x", "y", "width", "height", "rx", "ry"})) ||
           (element == "circle" && one_of(key, {"cx", "cy", "r"})) ||
           (element == "ellipse" && one_of(key, {"cx", "cy", "rx", "ry"})) ||
           (element == "line" && one_of(key, {"x1", "y1", "x2", "y2"}));
}

bool descriptive(TextView element) { return element == "title" || element == "desc"; }

struct SvgInput {
    std::string xml;
    double width = 0;
    double height = 0;
    bool uneven_viewport_scale = false;
};

void root_attributes(SvgInput& input, const Attributes& attrs) {
    double view_width = 0, view_height = 0;
    TextView aspect = "xMidYMid meet";
    for (const auto& [key, value] : attrs) {
        if (key == "xmlns") {
            if (value != "http://www.w3.org/2000/svg") invalid("unexpected root namespace");
        } else if (key == "width" || key == "height") {
            const auto size = length(value);
            if (size <= 0) invalid("viewport dimensions must be positive");
            (key == "width" ? input.width : input.height) = size;
            attribute(input.xml, key, value);
        } else if (key == "viewBox") {
            auto numbers = value;
            number(numbers);
            separator(numbers);
            number(numbers);
            separator(numbers);
            view_width = number(numbers);
            separator(numbers);
            view_height = number(numbers);
            if (view_width <= 0 || view_height <= 0 || !numbers.empty()) invalid("invalid viewBox");
            attribute(input.xml, key, value);
        } else if (key == "preserveAspectRatio") {
            const auto split = std::find_if(value.begin(), value.end(), space) - value.begin();
            const auto alignment = value.substr(0, split);
            const auto mode = trim(value.substr(split));
            if (value != "none" &&
                !(one_of(alignment, {"xMinYMin", "xMinYMid", "xMinYMax", "xMidYMin", "xMidYMid",
                                     "xMidYMax", "xMaxYMin", "xMaxYMid", "xMaxYMax"}) &&
                  one_of(mode, {"", "meet", "slice"})))
                invalid("invalid preserveAspectRatio");
            aspect = value;
        }
    }
    // NanoSVG defaults to stretching, unlike SVG's xMidYMid meet.
    // Its alignment matcher also expects a lower-case 'y'.
    std::string vendor_aspect(aspect);
    std::replace(vendor_aspect.begin(), vendor_aspect.end(), 'Y', 'y');
    attribute(input.xml, "preserveAspectRatio", vendor_aspect);
    if (!input.width) input.width = view_width;
    if (!input.height) input.height = view_height;
    if (input.width <= 0 || input.height <= 0)
        invalid("width and height or a viewBox are required");
    if (view_width && aspect == "none")
        input.uneven_viewport_scale =
            std::abs(input.width / view_width - input.height / view_height) >
            1e-6 * std::max(input.width / view_width, input.height / view_height);
}

void append_tag(SvgInput& input, TextView element, const Attributes& attrs, bool empty) {
    input.xml += '<';
    input.xml += element;
    if (element == "svg") root_attributes(input, attrs);
    TextView style;
    Attributes paint;
    for (const auto& [key, value] : attrs) {
        if (key == "id" || (element == "svg" && (key.starts_with("xmlns:") ||
            one_of(key, {"xmlns", "version", "width", "height", "viewBox", "preserveAspectRatio"}))))
            continue;
        if (key == "style") {
            style = value;
        } else if (geometry_length(element, key)) {
            if (length(value) < 0 && one_of(key, {"width", "height", "r", "rx", "ry"}))
                invalid("negative shape length");
            attribute(input.xml, key, value);
        } else if (element == "path" && key == "d") {
            validate_path(value);
            attribute(input.xml, key, value);
        } else if (one_of(element, {"polygon", "polyline"}) && key == "points") {
            auto coordinates = value;
            while (!coordinates.empty()) {
                number(coordinates);
                separator(coordinates);
                number(coordinates);
                separator(coordinates);
            }
            attribute(input.xml, key, value);
        } else {
            paint.emplace_back(key, value);
        }
    }
    // XML presentation attributes have lower precedence than inline style,
    // regardless of their order in the source.
    inline_style(paint, style);
    for (const auto& [key, value] : paint) presentation(input.xml, element, key, value);
    if (paint.size() > 64) throw std::length_error("SVG presentation attribute limit");
    input.xml += empty ? " />" : ">";
}

// Make a supported SVG subset explicit before handing it to NanoSVG, which
// otherwise skips unknown elements and attributes and accepts malformed XML.
SvgInput prepare(TextView source) {
    if (source.size() > 1024 * 1024) throw std::length_error("SVG input byte limit");
    if (source.find('\0') != source.npos) invalid("embedded NUL");
    take(source, "\xef\xbb\xbf");
    SvgInput input;
    std::vector<TextView> open;
    bool root = false;
    bool declaration = false;
    while (!source.empty()) {
        const auto start = source.find('<');
        if ((open.empty() || !descriptive(open.back())) && !trim(source.substr(0, start)).empty())
            invalid("unexpected text");
        if (start == source.npos) break;
        source.remove_prefix(start + 1);
        if (take(source, "!--")) {
            const auto end = source.find("--");
            if (end == source.npos || source.substr(end, 3) != "-->") invalid("invalid XML comment");
            source.remove_prefix(end + 3);
            continue;
        }
        if (!root && !declaration && source.starts_with("?xml") &&
            source.size() > 4 && space(source[4])) {
            const auto end = source.find("?>");
            if (end == source.npos) invalid("unterminated XML declaration");
            source.remove_prefix(end + 2);
            declaration = true;
            continue;
        }
        if (source.starts_with("!") || source.starts_with("?")) unsupported("XML declaration or directive");
        const bool closing = take(source, "/");
        const auto element = name(source);
        if (closing) {
            source = trim(source);
            if (open.empty() || open.back() != element || !take(source, ">"))
                invalid("mismatched closing tag");
            open.pop_back();
            if (!descriptive(element) && element != "defs") {
                input.xml += "</";
                input.xml += element;
                input.xml += '>';
            }
            continue;
        }
        if (!root) {
            if (element != "svg") invalid("expected a standalone <svg> root");
            root = true;
        } else {
            if (open.empty()) invalid("multiple SVG roots");
            if (one_of(open.back(), {"svg", "g"})) {
                if (!shape(element) && !descriptive(element) && !one_of(element, {"g", "defs"}))
                    unsupported("element <" + std::string(element) + ">");
            } else if (!shape(open.back()) || !descriptive(element)) {
                unsupported("element <" + std::string(element) + "> within <" +
                            std::string(open.back()) + ">");
            }
        }
        Attributes attrs;
        while (!source.starts_with(">") && !source.starts_with("/>")) {
            if (source.empty() || !space(source.front())) invalid("expected attribute or tag end");
            source = trim(source);
            if (source.starts_with(">") || source.starts_with("/>")) break;
            const auto key = name(source);
            if (std::any_of(attrs.begin(), attrs.end(), [&](const auto& item) { return item.first == key; }))
                invalid("duplicate XML attribute");
            if (attrs.size() == 64) throw std::length_error("SVG attribute limit");
            source = trim(source);
            if (!take(source, "=")) invalid("expected '=' after attribute");
            source = trim(source);
            if (source.empty() || (source.front() != '\'' && source.front() != '"'))
                invalid("expected quoted attribute value");
            const auto end = source.find(source.front(), 1);
            if (end == source.npos) invalid("unterminated attribute value");
            const auto value = trim(source.substr(1, end - 1));
            if (value.find_first_of("<>&\"") != value.npos)
                unsupported("quoted markup or entity in attribute");
            attrs.emplace_back(key, value);
            source.remove_prefix(end + 1);
        }
        const bool empty = take(source, "/>");
        if (!empty && !take(source, ">")) invalid("unterminated start tag");
        if (open.size() == 64) throw std::length_error("SVG nesting limit");
        if (!empty) open.push_back(element);
        if (!descriptive(element) && element != "defs") append_tag(input, element, attrs, empty);
    }
    if (!root || !open.empty()) invalid("missing or unclosed SVG root");
    return input;
}

std::optional<Color> color(const NSVGpaint& paint) {
    if (paint.type == NSVG_PAINT_NONE) return std::nullopt;
    if (paint.type != NSVG_PAINT_COLOR || (paint.color >> 24) != 255)
        unsupported("translucent or non-solid paint");
    return Color{(paint.color & 255) / 255.0, ((paint.color >> 8) & 255) / 255.0,
                 ((paint.color >> 16) & 255) / 255.0};
}

bool uniform_scale(const float* matrix) {
    const double a = matrix[0], b = matrix[1], c = matrix[2], d = matrix[3];
    const auto first = a * a + b * b;
    const auto second = c * c + d * d;
    const auto tolerance = 1e-6 * std::max(first, second);
    return first > 0 && second > 0 && std::abs(first - second) <= tolerance &&
           std::abs(a * c + b * d) <= tolerance;
}

Path drawing_path(const NSVGshape& shape, double height, std::size_t& remaining) {
    std::vector<const NSVGpath*> subpaths;
    for (auto* subpath = shape.paths; subpath; subpath = subpath->next) {
        if (subpath->npts < 4 || subpath->npts % 3 != 1) invalid("invalid NanoSVG path");
        const auto count = 1 + static_cast<std::size_t>(subpath->npts - 1) / 3;
        if (count > remaining) throw std::length_error("SVG drawing path segment limit");
        remaining -= count;
        subpaths.push_back(subpath);
    }
    // The vendor prepends each subpath and inserts a synthetic cubic for close.
    // Restore order and replace only that final synthetic cubic with ClosePath.
    Path output;
    for (auto it = subpaths.rbegin(); it != subpaths.rend(); ++it) {
        const auto& path = **it;
        const auto* points = path.pts;
        output.move_to(points[0], height - points[1]);
        const int last = path.npts - (path.closed ? 3 : 0);
        for (int i = 1; i < last; i += 3)
            output.cubic_to(points[2*i], height - points[2*i+1],
                            points[2*i+2], height - points[2*i+3],
                            points[2*i+4], height - points[2*i+5]);
        if (path.closed) output.close();
    }
    return output;
}

bool stroke_first(unsigned char paint_order) {
    for (unsigned index = 0; index < 3; ++index) {
        const auto phase = (paint_order >> (2 * index)) & 3;
        if (phase == NSVG_PAINT_FILL || phase == NSVG_PAINT_STROKE)
            return phase == NSVG_PAINT_STROKE;
    }
    return false;
}

}

Drawing import_svg(std::string_view source) {
    auto input = prepare(source);
    // SVG's CSS px are 1/96 in. Request output coordinates in PDF points.
    std::unique_ptr<NSVGimage, decltype(&nsvgDelete)> image(
        nsvgParse(input.xml.data(), "pt", 96), &nsvgDelete);
    if (!image) throw std::runtime_error("SVG: NanoSVG could not allocate an image");
    Drawing result;
    // NanoSVG scales path coordinates to the output units, but leaves the
    // NSVGimage dimensions in source px.
    result.width = input.width * 72 / 96;
    result.height = input.height * 72 / 96;
    std::size_t remaining = Drawing::max_segments;
    for (const auto* shape = image->shapes; shape; shape = shape->next) {
        if (!(shape->flags & NSVG_FLAGS_VISIBLE)) continue;
        const auto fill = color(shape->fill);
        std::optional<Stroke> stroke;
        if (const auto rgb = color(shape->stroke); rgb && shape->strokeWidth != 0) {
            if (input.uneven_viewport_scale || !uniform_scale(shape->xform))
                unsupported("stroke under a nonuniform or skew transform");
            stroke = Stroke{*rgb, shape->strokeWidth, shape->miterLimit};
        }
        if (!fill && !stroke) continue;
        const auto rule = shape->fillRule == NSVG_FILLRULE_EVENODD ? FillRule::even_odd : FillRule::nonzero;
        const bool split = fill && stroke && stroke_first(shape->paintOrder);
        if (result.operations.size() + (split ? 2 : 1) > Drawing::max_operations)
            throw std::length_error("SVG drawing operation limit");
        const auto segments_before = remaining;
        auto path = drawing_path(*shape, result.height, remaining);
        if (split) {
            const auto segments = segments_before - remaining;
            if (segments > remaining) throw std::length_error("SVG drawing path segment limit");
            remaining -= segments;
            result.operations.emplace_back(Paint{path, std::nullopt, stroke, rule});
            stroke.reset();
        }
        result.operations.emplace_back(Paint{std::move(path), fill, stroke, rule});
    }
    result.validate();
    return result;
}

}
