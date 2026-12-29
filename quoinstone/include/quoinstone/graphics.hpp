#pragma once

#include <cmath>
#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace quoinstone::graphics {

// Coordinates and line widths are in PDF points (1/72 in). The positive
// axes point right and up, with the drawing's baseline at y = 0.
struct Point { double x=0, y=0; };
struct Color { double red=0, green=0, blue=0; }; // Device RGB, [0, 1].

struct MoveTo { Point point; };
struct LineTo { Point point; };
struct CubicTo { Point first, second, end; };
struct ClosePath {};
using Segment = std::variant<MoveTo, LineTo, CubicTo, ClosePath>;

struct Path {
    std::vector<Segment> segments;

    Path& move_to(double x, double y) { segments.emplace_back(MoveTo{{x,y}}); return *this; }
    Path& line_to(double x, double y) { segments.emplace_back(LineTo{{x,y}}); return *this; }
    Path& cubic_to(double ax, double ay, double bx, double by, double x, double y) {
        segments.emplace_back(CubicTo{{ax,ay},{bx,by},{x,y}});
        return *this;
    }
    Path& close() { segments.emplace_back(ClosePath{}); return *this; }

    static Path rectangle(double x, double y, double width, double height) {
        Path path;
        path.move_to(x,y).line_to(x+width,y).line_to(x+width,y+height)
            .line_to(x,y+height).close();
        return path;
    }
};

enum class FillRule { nonzero, even_odd };
struct Stroke { Color color; double width=1, miter_limit=10; }; // Solid, butt caps, miter joins.
struct Paint {
    Path path;
    std::optional<Color> fill;
    std::optional<Stroke> stroke;
    FillRule rule=FillRule::nonzero;
};

struct Clip { Path path; FillRule rule=FillRule::nonzero; };
struct Save {};
struct Restore {};

// Append the affine matrix taking (x,y) to (a*x+c*y+e, b*x+d*y+f).
// Subsequent operation coordinates are interpreted in this new local space.
struct Transform {
    double a=1, b=0, c=0, d=1, e=0, f=0;
    static Transform translation(double x, double y) { return {1,0,0,1,x,y}; }
    static Transform scaling(double x, double y) { return {x,0,0,y,0,0}; }
    static Transform rotation(double radians) {
        const auto cosine=std::cos(radians), sine=std::sin(radians);
        return {cosine,sine,-sine,cosine,0,0};
    }
};

// A single UTF-8 label at a local baseline origin, using the document font.
struct Text { Point origin; std::string text; double size=10; Color color; };
using Operation = std::variant<Paint, Clip, Save, Restore, Transform, Text>;

struct Drawing {
    // Nonnegative box dimensions; output is clipped to [0,width] × [-depth,height].
    double width=0, height=0, depth=0;
    std::vector<Operation> operations;

    static constexpr std::size_t max_operations=4096, max_segments=16384,
                                 max_text_bytes=65536, max_stack_depth=24;
    static constexpr double max_coordinate=1e8;

    // Check an input drawing before storing or rendering it. Path and text
    // budgets are cumulative across all operations; the save stack is local.
    void validate() const;
};

// Absolute page-space baseline origin and its local drawing.
struct PlacedDrawing { double x=0, y=0; Drawing drawing; };

inline void Drawing::validate() const {
    auto coordinate=[](double value) {
        if (!std::isfinite(value) || std::abs(value)>max_coordinate)
            throw std::invalid_argument("drawing coordinate outside supported range");
    };
    auto point=[&](Point value) { coordinate(value.x); coordinate(value.y); };
    auto color=[](Color value) {
        for (auto component : {value.red,value.green,value.blue})
            if (!(component>=0 && component<=1))
                throw std::invalid_argument("drawing RGB component outside [0,1]");
    };
    auto fill_rule=[](FillRule rule) {
        if (rule!=FillRule::nonzero && rule!=FillRule::even_odd)
            throw std::invalid_argument("invalid drawing fill rule");
    };
    coordinate(width);
    coordinate(height);
    coordinate(depth);
    coordinate(height+depth);
    if (width<0 || height<0 || depth<0)
        throw std::invalid_argument("negative drawing extent");
    if (operations.size()>max_operations)
        throw std::length_error("drawing operation limit");
    std::size_t segments=0, bytes=0, saves=0;
    auto path=[&](const Path& value) {
        if (value.segments.empty())
            throw std::invalid_argument("empty drawing path");
        if (value.segments.size()>max_segments-segments)
            throw std::length_error("drawing path segment limit");
        segments+=value.segments.size();
        bool subpath=false;
        for (const auto& segment : value.segments) {
            if (const auto* move=std::get_if<MoveTo>(&segment)) {
                point(move->point);
                subpath=true;
                continue;
            }
            if (!subpath) throw std::invalid_argument("drawing subpath must begin with move_to");
            if (const auto* line=std::get_if<LineTo>(&segment)) {
                point(line->point);
            } else if (const auto* cubic=std::get_if<CubicTo>(&segment)) {
                point(cubic->first); point(cubic->second); point(cubic->end);
            } else {
                subpath=false;
            }
        }
    };
    for (const auto& operation : operations) {
        if (const auto* paint=std::get_if<Paint>(&operation)) {
            path(paint->path);
            fill_rule(paint->rule);
            if (!paint->fill && !paint->stroke)
                throw std::invalid_argument("drawing paint requires a fill or stroke");
            if (paint->fill) color(*paint->fill);
            if (paint->stroke) {
                color(paint->stroke->color);
                coordinate(paint->stroke->width);
                if (paint->stroke->width<0)
                    throw std::invalid_argument("negative drawing stroke width");
                coordinate(paint->stroke->miter_limit);
                if (paint->stroke->miter_limit<1)
                    throw std::invalid_argument("drawing miter limit below 1");
            }
        } else if (const auto* clip=std::get_if<Clip>(&operation)) {
            path(clip->path);
            fill_rule(clip->rule);
        } else if (std::holds_alternative<Save>(operation)) {
            if (++saves>max_stack_depth) throw std::length_error("drawing save stack limit");
        } else if (std::holds_alternative<Restore>(operation)) {
            if (!saves) throw std::invalid_argument("drawing restore without save");
            --saves;
        } else if (const auto* transform=std::get_if<Transform>(&operation)) {
            for (auto value : {transform->a,transform->b,transform->c,transform->d,transform->e,transform->f})
                coordinate(value);
            if (transform->a*transform->d==transform->b*transform->c)
                throw std::invalid_argument("singular drawing transform");
        } else if (const auto* text=std::get_if<Text>(&operation)) {
            point(text->origin);
            color(text->color);
            coordinate(text->size);
            if (text->size<=0) throw std::invalid_argument("nonpositive drawing text size");
            if (text->text.size()>max_text_bytes-bytes)
                throw std::length_error("drawing text limit");
            bytes+=text->text.size();
        }
    }
    if (saves) throw std::invalid_argument("drawing save without restore");
}

}
