#include <postscript/vector_backend.hpp>
#include "raster_paint.hpp"
#include <mulib-coverage.h>
#include <mulib-stroker.h>
#include <mulib-dashpath.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace quoinstone::postscript {
namespace {

using namespace raster;

constexpr std::size_t max_pixels = 64 * 1024 * 1024;
constexpr std::size_t max_edges = 262144;

int dimension(double points, double dpi) {
    const double n = std::ceil(points * dpi / 72.0);
    if (!std::isfinite(points) || !std::isfinite(dpi) || points <= 0 ||
        dpi <= 0 || !std::isfinite(n) || n < 1 || n > 1000000)
        throw std::invalid_argument("invalid raster page geometry");
    return static_cast<int>(n);
}

void finish(mulib_canvas_path& path) {
    if (!path.open) return;
    if (path.count == path.first) {
        path.open = 0;
    } else if (!mulib_path_finish_contour(&path)) {
        throw std::invalid_argument("raster path exceeds edge limit");
    }
}

void build_path(const RecordedPath& input, mulib_canvas_path& path,
                const Transform& transform, double tolerance, bool stroke) {
    auto point = [&](const PathSegment& s, unsigned i) {
        return map(transform, s.points[i], s.points[i+1]);
    };
    bool has_segment = false;
    auto end_contour = [&](bool close) {
        if (stroke && path.open && path.count == path.first && (has_segment || close)) {
            if (!mulib_path_stroke_dot(&path, path.origin, path.origin))
                throw std::invalid_argument("raster path exceeds edge limit");
        } else if (stroke && !close) {
            path.open = 0;
        } else {
            finish(path);
        }
        has_segment = false;
    };
    for (const auto& segment : input) {
        bool ok = false;
        switch (segment.operation) {
        case PathOperation::move_to:
            end_contour(false);
            ok = mulib_path_begin_at(&path, point(segment, 0));
            break;
        case PathOperation::line_to: {
            auto p = point(segment, 0);
            has_segment = true;
            ok = mulib_path_segment(&path, p);
            break;
        }
        case PathOperation::curve_to: {
            has_segment = true;
            ok = mulib_path_curve(&path, point(segment, 0), point(segment, 2),
                                  point(segment, 4), tolerance);
            break;
        }
        case PathOperation::close_path:
            if (!path.open) throw std::invalid_argument("invalid raster close");
            {
                const auto origin = path.origin;
                end_contour(true);
                ok = mulib_path_begin_at(&path, origin);
            }
            break;
        }
        if (!ok) throw std::invalid_argument("invalid or oversized raster path");
    }
    end_contour(false);
}

struct Geometry {
    mulib_fill_rule rule = MULIB_NONZERO;
    std::vector<mulib_edge> edges;

    mulib_canvas_path view() const {
        mulib_canvas_path path{};
        path.edges = const_cast<mulib_edge*>(edges.data()); // Coverage takes a read-only view.
        path.capacity = path.count = edges.size();
        return path;
    }

    bool covers(mulib_xy p, std::size_t& budget) const {
        if (edges.size() >= budget) throw std::length_error("pattern sampling exceeds work limit");
        budget -= edges.size()+1;
        const auto path = view();
        return mulib_coverage_contains(&path, rule, p);
    }
};

struct Workspace {
    explicit Workspace(Transform transform) : device(transform) {}
    Transform device;
    std::vector<mulib_edge> edges = std::vector<mulib_edge>(max_edges);
    std::vector<mulib_edge> outlines = std::vector<mulib_edge>(max_edges);
    std::vector<mulib_edge> dash_edges;
    std::size_t remaining = 4*max_edges;

    Geometry retain(const mulib_canvas_path& path, mulib_fill_rule rule) {
        if (path.count > remaining) throw std::length_error("raster paint exceeds total edge limit");
        remaining -= path.count;
        for (std::size_t i = 0; i < path.count; ++i)
            if (!mulib_xy_valid(path.edges[i].a) || !mulib_xy_valid(path.edges[i].b))
                throw std::invalid_argument("invalid raster edge");
        return {rule, {path.edges, path.edges+path.count}};
    }

    Geometry shape(const RecordedMark& mark) {
        const bool stroke = mark.operation == PaintOperation::stroke;
        if (!stroke && mark.operation != PaintOperation::fill && mark.operation != PaintOperation::even_odd_fill)
            throw std::invalid_argument("unsupported raster paint operation");
        mulib_canvas_path path{};
        path.edges = edges.data();
        path.capacity = edges.size();
        mulib_canvas_path outline{};
        outline.edges = outlines.data(); outline.capacity = outlines.size();
        if (stroke) {
            const auto& m = mark.ctm;
            for (double v : m) if (!std::isfinite(v)) throw std::invalid_argument("invalid stroke CTM");
            const bool hairline = mark.stroke.width == 0;
            const bool user_path = !hairline || !mark.stroke.dash.empty();
            if (mark.stroke.line_cap > 2 || mark.stroke.line_join > 2 ||
                !std::isfinite(mark.stroke.miter_limit) || mark.stroke.miter_limit < 1)
                throw std::invalid_argument("unsupported stroke style");
            if (user_path) {
                const double scale = std::hypot(device[0]*m[0], device[3]*m[1]) +
                                     std::hypot(device[0]*m[2], device[3]*m[3]);
                if (!(scale > 0) || !std::isfinite(scale))
                    throw std::invalid_argument("invalid stroke scale");
                build_path(mark.path, path, inverse(m), 0.25/scale, true);
            } else {
                build_path(mark.path, path, device, 0.25, true);
            }
            mulib_canvas_path dashed{};
            if (!mark.stroke.dash.empty()) {
                dash_edges.resize(max_edges);
                dashed.edges = dash_edges.data();
                dashed.capacity = dash_edges.size();
                if (!mulib_dash_path(&path, mark.stroke.dash.data(), mark.stroke.dash.size(),
                                     mark.stroke.dash_offset, &dashed))
                    throw std::invalid_argument("unsupported or oversized dashed stroke");
                path = dashed;
            }
            auto to_device = [&](mulib_canvas_path& geometry) {
                auto transform = [&](mulib_xy p) {
                    const auto q = map(m, p.x, p.y);
                    return map(device, q.x, q.y);
                };
                for (std::size_t i = 0; i < geometry.count; ++i) {
                    geometry.edges[i].a = transform(geometry.edges[i].a);
                    geometry.edges[i].b = transform(geometry.edges[i].b);
                }
            };
            if (hairline && user_path) to_device(path);
            mulib_pen pen{};
            pen.width = hairline ? 1 : std::abs(mark.stroke.width);
            pen.miter_limit = mark.stroke.miter_limit;
            pen.cap = static_cast<mulib_cap>(mark.stroke.line_cap);
            pen.join = mark.stroke.line_join == 0 ? MULIB_JOIN_MITER :
                       mark.stroke.line_join == 1 ? MULIB_JOIN_ROUND : MULIB_JOIN_BEVEL;
            if (!mulib_stroke_outline(&path, pen, &outline))
                throw std::invalid_argument("unsupported or oversized stroke");
            if (!hairline) to_device(outline);
            path = outline;
        } else {
            build_path(mark.path, path, device, 0.25, false);
        }
        return retain(path, mark.operation == PaintOperation::even_odd_fill ? MULIB_EVEN_ODD : MULIB_NONZERO);
    }

    std::vector<Geometry> clips(const RecordedMark& mark) {
        std::vector<Geometry> result;
        std::size_t clip_edges = 0;
        for (const auto& clip : mark.clip) {
            if (clip.rule != FillRule::nonzero && clip.rule != FillRule::even_odd)
                throw std::invalid_argument("invalid clip rule");
            mulib_canvas_path path{};
            path.edges = edges.data(); path.capacity = edges.size();
            build_path(clip.path, path, device, 0.25, false);
            if (path.count > max_edges-clip_edges)
                throw std::length_error("raster clips exceed edge limit");
            clip_edges += path.count;
            result.push_back(retain(path, clip.rule == FillRule::even_odd ? MULIB_EVEN_ODD : MULIB_NONZERO));
        }
        return result;
    }
};

struct Tile {
    Transform to_cell, from_cell;
    Box bbox;
    std::array<double, 2> step;
    std::array<unsigned, 2> copies{};
};

struct Paint {
    std::optional<Geometry> shape;
    std::vector<Geometry> clips;
    std::optional<Box> page_clip;
    std::optional<Shading> shading;
    std::optional<Tile> tile;
    std::vector<Paint> cell;
    uint32_t solid = 0;

    Paint(const RecordedMark& mark, Workspace& work, unsigned depth = 0) {
        if (depth > 16) throw std::length_error("raster pattern nesting exceeds limit");
        if (const auto* use_cie = field(mark.details, "use_cie_color"); use_cie && as<bool>(use_cie))
            throw std::invalid_argument("UseCIEColor device remapping is unsupported in preview");
        if (field(mark.details, "halftone"))
            throw std::invalid_argument("custom halftones are unsupported in preview");
        if (mark.operation != PaintOperation::shading) shape = work.shape(mark);
        clips = work.clips(mark);
        if (mark.page_clip_size) {
            const auto [width, height] = *mark.page_clip_size;
            if (!std::isfinite(width) || !std::isfinite(height) || width < 0 || height < 0)
                throw std::invalid_argument("invalid page clip");
            page_clip = Box{0, 0, width, height};
        }
        const auto* pattern = field(mark.details, "pattern");
        auto prepare_shading = [&](const Object& data, const Transform& matrix, bool is_pattern) {
            if (const auto* custom = field(mark.details, "custom_process_conversion");
                custom && as<bool>(custom) && shading_space(data) == DeviceSpace::rgb)
                throw std::invalid_argument("custom RGB-to-CMYK conversion for shading is unsupported");
            shading.emplace(data, matrix, is_pattern);
        };
        if (!shape) {
            prepare_shading(as<Object>(field(mark.details, "shading")), mark.ctm, false);
        } else if (pattern) {
            const auto& data = as<Object>(pattern);
            const auto matrix = numbers<6>(field(data, "matrix"));
            const auto type = number(field(data, "type"));
            if (type == 2) {
                if (mark.pattern_cell) throw std::invalid_argument("unexpected shading pattern cell");
                prepare_shading(as<Object>(field(data, "shading")), matrix, true);
            } else if (type == 1 && mark.pattern_cell) {
                tile = Tile{inverse(matrix), matrix, numbers<4>(field(data, "bbox")),
                            numbers<2>(field(data, "step"))};
                const double tiling = number(field(data, "tiling"));
                if (tiling != 1 && tiling != 2 && tiling != 3)
                    throw std::invalid_argument("invalid raster pattern tiling type");
                for (unsigned i = 0; i < 2; ++i) {
                    const double step = std::abs(tile->step[i]);
                    const double extent = tile->bbox[i+2]-tile->bbox[i];
                    const double copies = std::ceil(extent/step);
                    if (!(step > 0) || !(copies >= 0 && copies <= 256))
                        throw std::invalid_argument("invalid or excessively overlapping raster pattern");
                    tile->step[i] = step;
                    tile->copies[i] = static_cast<unsigned>(copies);
                }
                if (tile->copies[0]*tile->copies[1] > 256)
                    throw std::length_error("raster pattern overlap exceeds limit");
                for (const auto& item : *mark.pattern_cell) cell.emplace_back(item, work, depth+1);
            } else {
                throw std::invalid_argument("unsupported or missing raster pattern cell");
            }
        } else {
            if (mark.pattern_cell) throw std::invalid_argument("pattern cell without pattern metadata");
            // setcolorspace initializes Pattern with an empty tiling pattern.
            if (mark.color_space != "Pattern" || !mark.color.empty()) solid = solid_color(mark);
        }
    }

    uint32_t sample(mulib_xy page_point, const Transform& device,
                    std::size_t& budget) const {
        if (!budget) throw std::length_error("pattern sampling exceeds work limit");
        --budget;
        if (shading) return shading->sample(page_point);
        if (!tile) return solid;
        if (cell.empty()) return 0;
        const auto position = map(tile->to_cell, page_point.x, page_point.y);
        const auto& box = tile->bbox;
        const auto& step = tile->step;
        const mulib_xy first{mulib_tile_first(position.x, box[0], step[0]),
                             mulib_tile_first(position.y, box[1], step[1])};
        if (!std::isfinite(first.x) || !std::isfinite(first.y))
            throw std::invalid_argument("pattern coordinate overflow");
        for (unsigned y = 0; y < tile->copies[1]; ++y) {
            for (unsigned x = 0; x < tile->copies[0]; ++x) {
                if (!budget) throw std::length_error("pattern sampling exceeds work limit");
                --budget;
                const mulib_xy local{first.x+x*step[0], first.y+y*step[1]};
                if (!contains(box, local)) continue;
                const auto point = map(tile->from_cell, local.x, local.y);
                const auto pixel = map(device, point.x, point.y);
                // Later paints in one cell obscure earlier paints.
                for (auto item = cell.rbegin(); item != cell.rend(); ++item) {
                    if (!budget) throw std::length_error("pattern sampling exceeds work limit");
                    --budget;
                    if (item->page_clip && !contains(*item->page_clip, point)) continue;
                    if (item->shape && !item->shape->covers(pixel, budget)) continue;
                    if (!std::all_of(item->clips.begin(), item->clips.end(), [&](const Geometry& clip) {
                        return clip.covers(pixel, budget);
                    })) continue;
                    if (const auto color = item->sample(point, device, budget)) return color;
                }
            }
        }
        return 0;
    }
};

} // namespace

RasterPage MillstoneRasterizer::rasterize(const RecordedPage& page) {
    const int width = dimension(page.width_points, page.x_dpi);
    const int height = dimension(page.height_points, page.y_dpi);
    const auto pixels = static_cast<std::size_t>(width)*height;
    if (pixels > max_pixels) throw std::length_error("raster page exceeds pixel limit");
    std::vector<std::uint32_t> storage(pixels, 0xffffffffu);
    const mulib_box bounds{0, 0, width, height};
    Workspace work({page.x_dpi/72, 0, 0, -page.y_dpi/72, 0, page.height_points*page.y_dpi/72});
    const auto to_page = inverse(work.device);
    std::vector<mulib_crossing> crossings(2*max_edges);
    std::vector<uint16_t> masks(width), tmp(width);
    std::size_t sample_budget = 256*1024*1024;
    auto coverage = [&](const Geometry& geometry, int y, std::vector<uint16_t>& dst) {
        const auto path = geometry.view();
        if (!mulib_coverage_row(&path, geometry.rule, bounds, y, crossings.data(),
                                    crossings.size(), dst.data(), dst.size()))
            throw std::runtime_error("Millstone coverage failed");
    };
    for (const auto& mark : page.marks) {
        work.remaining = 4*max_edges;
        const Paint paint(mark, work);
        const bool varying = paint.tile || paint.shading;
        if (!varying && !paint.solid) continue;
        for (int y = 0; y < height; ++y) {
            if (paint.shape) coverage(*paint.shape, y, masks);
            else std::fill(masks.begin(), masks.end(), 0xffffu);
            for (const auto& clip : paint.clips) {
                coverage(clip, y, tmp);
                mulib_coverage_intersect(masks.data(), tmp.data(), width);
            }
            for (int x = 0; x < width; ++x) {
                if (!masks[x]) continue;
                auto& dest = storage[static_cast<std::size_t>(y)*width+x];
                uint16_t painted = 0;
                unsigned red = 0, green = 0, blue = 0, covered = 0;
                for (unsigned sy = 0; sy < 4; ++sy) for (unsigned sx = 0; sx < 4; ++sx) {
                    const auto bit = static_cast<uint16_t>(1u << (4*sy+sx));
                    if (!(masks[x] & bit)) continue;
                    const mulib_xy pixel{x+(sx+.5)/4, y+(sy+.5)/4};
                    const auto point = map(to_page, pixel.x, pixel.y);
                    if (paint.page_clip && !contains(*paint.page_clip, point)) continue;
                    if (!varying) {
                        painted |= bit;
                        continue;
                    }
                    const auto color = paint.sample(point, work.device, sample_budget);
                    if (!color) continue;
                    ++covered;
                    red += (color >> 16) & 255;
                    green += (color >> 8) & 255;
                    blue += color & 255;
                }
                if (!varying) {
                    const unsigned alpha = mulib_coverage_alpha(painted);
                    red = (((paint.solid >> 16)&255)*alpha + ((dest >> 16)&255)*(255-alpha)+127)/255;
                    green = (((paint.solid >> 8)&255)*alpha + ((dest >> 8)&255)*(255-alpha)+127)/255;
                    blue = ((paint.solid&255)*alpha + (dest&255)*(255-alpha)+127)/255;
                } else {
                    const unsigned missing = 16-covered;
                    red = (red + ((dest >> 16)&255)*missing+8)/16;
                    green = (green + ((dest >> 8)&255)*missing+8)/16;
                    blue = (blue + (dest&255)*missing+8)/16;
                }
                dest = mulib_rgba8(red, green, blue, 255);
            }
        }
    }
    RasterPage result;
    result.width = width;
    result.height = height;
    result.rgba.resize(pixels * 4);
    for (std::size_t i = 0; i < pixels; ++i) {
        const auto p = storage[i];
        result.rgba[4*i] = static_cast<std::uint8_t>(p >> 16);
        result.rgba[4*i+1] = static_cast<std::uint8_t>(p >> 8);
        result.rgba[4*i+2] = static_cast<std::uint8_t>(p);
        result.rgba[4*i+3] = 255;
    }
    return result;
}

} // namespace quoinstone::postscript
