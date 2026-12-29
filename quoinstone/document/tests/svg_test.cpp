#include <quoinstone/svg.hpp>

#include <iostream>

namespace {

using namespace quoinstone::graphics;

void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void near(double actual, double expected, const char* message) {
    check(std::abs(actual - expected) < 1e-4, message);
}

void rejects(std::string_view input, std::string_view diagnostic) {
    try {
        import_svg(input);
    } catch (const std::invalid_argument& error) {
        if (std::string_view(error.what()).find(diagnostic) != std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("invalid SVG was accepted");
}

const Paint& paint(const Drawing& drawing, std::size_t index) {
    return std::get<Paint>(drawing.operations.at(index));
}

void units_and_viewport() {
    const auto drawing = import_svg(R"svg(<?xml version="1.0"?>
        <svg xmlns="http://www.w3.org/2000/svg" width="1in" height="25.4mm"
             viewBox="10 -20 40 20">
          <!-- Ignore markup in comments: <image href="unused"/> -->
          <title>Diagram</title>
          <path d="M10 -20 L50 0" fill="none" stroke="#1468b0" stroke-width="2"/>
        </svg>)svg");
    near(drawing.width, 72, "1 in viewport width");
    near(drawing.height, 72, "25.4 mm viewport height");
    near(drawing.depth, 0, "baseline at bottom of viewport");
    check(drawing.operations.size() == 1, "one painted path");
    const auto& line = paint(drawing, 0);
    check(!line.fill && line.stroke, "explicit stroke only");
    near(line.stroke->width, 3.6, "stroke width scaled by viewBox");
    near(line.stroke->miter_limit, 4, "SVG defaults stroke miter limit to four");
    near(line.stroke->color.red, 20.0 / 255, "stroke red");
    near(line.stroke->color.green, 104.0 / 255, "stroke green");
    near(line.stroke->color.blue, 176.0 / 255, "stroke blue");
    const auto from = std::get<MoveTo>(line.path.segments.front()).point;
    const auto to = std::get<CubicTo>(line.path.segments.back()).end;
    near(from.x, 0, "viewBox x offset");
    near(from.y, 54, "default aspect ratio centers vertically");
    near(to.x, 72, "viewBox right edge");
    near(to.y, 18, "SVG y runs down");

    const auto natural = import_svg(R"(<svg viewBox="0 0 96 24"/>)");
    near(natural.width, 72, "viewBox natural width in CSS pixels");
    near(natural.height, 18, "viewBox natural height in CSS pixels");
    const auto stretched = import_svg(R"(<svg width="40pt" height="10pt" viewBox="0 0 10 10"
                         preserveAspectRatio="none"><rect width="10" height="10"/></svg>)");
    const auto right = std::get<CubicTo>(paint(stretched, 0).path.segments[1]).end;
    near(right.x, 40, "explicit stretch across viewport");
    near(right.y, 10, "point viewport height");

    const auto curved = import_svg(R"(<svg viewBox="0 0 96 24">
        <path d="M12 12a12 12 0 0 1 24 0" fill="none" stroke="blue"/>
      </svg>)");
    const auto arc_end = std::get<CubicTo>(paint(curved, 0).path.segments.back()).end;
    near(arc_end.x, 27, "relative arc endpoint");
    near(arc_end.y, 9, "flipped arc endpoint");
}

void paint_and_geometry() {
    const auto drawing = import_svg(R"svg(
        <svg width="100px" height="100px">
          <g transform="translate(4 8) scale(2)" fill="rebeccapurple">
            <path style="fill: rgb(0, 128, 255); fill-rule: evenodd"
                  fill="red" d="M0 0H10V10H0ZM2 2H8V8H2Z"/>
            <rect width="15" height="9" rx="3" display="none" style="display:inline"/>
            <g display="none"><circle display="inline" r="8"/></g>
            <polyline points="0,0 5,0 3,3" fill="none" stroke="Black" stroke-width="0"/>
            <circle cx="7" cy="7" r="2" fill="white" stroke="red" paint-order="stroke"
                    stroke-miterlimit="3.5"/>
          </g>
        </svg>)svg");
    check(drawing.operations.size() == 4, "visibility, zero-width stroke and paint order");
    const auto& compound = paint(drawing, 0);
    check(compound.rule == FillRule::even_odd && compound.fill, "compound even-odd fill");
    near(compound.fill->red, 0, "style overrides presentation attribute");
    near(compound.fill->green, 128.0 / 255, "integer RGB green");
    near(compound.fill->blue, 1, "integer RGB blue");
    check(compound.path.segments.size() == 10, "two subpaths with normal close commands");
    const auto first = std::get<MoveTo>(compound.path.segments[0]).point;
    const auto second = std::get<MoveTo>(compound.path.segments[5]).point;
    near(first.x, 3, "transformed first subpath origin");
    near(first.y, 69, "transformed and flipped y");
    near(second.x, 6, "source subpath order and scaling");
    check(std::holds_alternative<ClosePath>(compound.path.segments[4]) &&
          std::holds_alternative<ClosePath>(compound.path.segments[9]), "closed subpaths");
    const auto& rounded = paint(drawing, 1);
    check(rounded.fill && rounded.path.segments.size() == 10, "rounded rectangle");
    near(rounded.fill->red, 102.0 / 255, "inherited named color");
    check(paint(drawing, 2).stroke && !paint(drawing, 2).fill &&
          !paint(drawing, 3).stroke && paint(drawing, 3).fill, "stroke paints before fill");
    near(paint(drawing, 2).stroke->width, 1.5, "uniform transform scales stroke");
    near(paint(drawing, 2).stroke->miter_limit, 3.5, "explicit stroke miter limit");
}

void unsupported_and_malformed() {
    rejects(R"(<svg width="10" height="10"><text>title</text></svg>)", "<text>");
    rejects(R"(<svg width="10" height="10"><use href="element"/></svg>)", "<use>");
    rejects(R"svg(<svg width="10" height="10"><g clip-path="url(#clip)"/></svg>)svg", "clip-path");
    rejects(R"(<svg width="10" height="10"><g style="opacity:.5"/></svg>)", "opacity");
    rejects(R"svg(<svg width="10" height="10"><rect fill="url(#missing)"/></svg>)svg", "paint value");
    rejects(R"(<svg width="10" height="10"><rect fill="currentColor"/></svg>)", "paint value");
    rejects(R"(<svg width="10" height="10"><path stroke-dasharray="2 2"/></svg>)", "dash");
    rejects(R"svg(<svg width="10" height="10"><g transform="scale()"/></svg>)svg", "transform");
    rejects(R"svg(<svg width="10" height="10"><g transform="scale(2 3)"><path d="M0 0V10"
                stroke="black"/></g></svg>)svg", "nonuniform");
    rejects(R"(<svg width="10" height="20" viewBox="0 0 10 10" preserveAspectRatio="none">
                <path d="M0 0V10" stroke="black"/></svg>)", "nonuniform");
    rejects(R"(<svg viewBox="0 0 -10 3"/>)", "viewBox");
    rejects(R"(<svg width="10%" height="10"/>)", "length unit");
    rejects(R"(<svg width="10" height="10"><path d="M0 0L1"/></svg>)", "number");
    rejects(R"(<svg width="10" height="10"><path d="M0 0X"/></svg>)", "unknown path");
    rejects(R"(<svg width="10" height="10"><path d="M0 0A.000001 100000000 0 0 1 100000000 0"/></svg>)",
            "arc outside");
    rejects(R"(<svg width="10" height="10"><g></svg>)", "mismatched");
    rejects(R"(<svg width="10" height="10"><g>)", "unclosed");
    rejects(R"(<!DOCTYPE svg SYSTEM "local.dtd"><svg width="10" height="10"/>)", "directive");
}

void drawing_limits() {
    std::string input = R"(<svg width="10" height="10">)";
    for (std::size_t i = 0; i <= Drawing::max_operations; ++i)
        input += R"(<path d="M0 0H1" fill="none" stroke="black"/>)";
    input += "</svg>";
    try {
        import_svg(input);
    } catch (const std::length_error& error) {
        check(std::string_view(error.what()).find("operation limit") != std::string_view::npos,
              "operation budget diagnostic");
        return;
    }
    throw std::runtime_error("SVG with too many operations was accepted");
}

}

int main() {
    try {
        units_and_viewport();
        paint_and_geometry();
        unsupported_and_malformed();
        drawing_limits();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
