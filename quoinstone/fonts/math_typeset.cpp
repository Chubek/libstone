#include "math_typeset.h"
#include "mulib-sfnt.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace quotex::math_font {
namespace qm = quoinstone::postscript::math;

Result read_font(std::span<const std::uint8_t> font, unsigned face_index,
                 MathConstants& constants, std::uint16_t& units_per_em) {
    MathConstants c{};
    auto result = read_constants(font, face_index, c);
    if (result != Result::ok) return result;
    mulib_sfnt_face_t face{};
    mulib_typecore_slice_t head{};
    std::uint16_t units;
    if (!mulib_sfnt_open_face(&face, font.data(), font.size(), face_index) ||
        !mulib_sfnt_face_table(&face, "head", &head) ||
        !mulib_typecore_read16be(head, 18, &units) || units < 16 || units > 16384)
        return Result::invalid_font;
    constants = c;
    units_per_em = units;
    return Result::ok;
}

namespace {
void place(qm::Box& b, qm::Box child, double x, double y) {
    b.metrics.width = std::max(b.metrics.width, x + child.metrics.width);
    b.metrics.ascent = std::max(b.metrics.ascent, y + child.metrics.ascent);
    b.metrics.descent = std::max(b.metrics.descent, child.metrics.descent - y);
    for (auto& m : child.text) { m.x += x; m.y += y; b.text.push_back(std::move(m)); }
    for (auto& r : child.rules) { r.x += x; r.y += y; b.rules.push_back(r); }
}

struct Builder {
    const qm::Measure& measure;
    const MathConstants& c;
    double root_size, upem;
    bool display;
    double size(unsigned level) const {
        return root_size * (level == 0 ? 1.0 : level == 1
            ? c.script_percent_scale_down / 100.0
            : c.script_script_percent_scale_down / 100.0);
    }
    double value(std::size_t index, unsigned level) const {
        return c.values.at(index) * size(level) / upem;
    }
    qm::Box make(const qm::Node& n, unsigned level) const {
        qm::Box b;
        const double s = size(level);
        switch (n.kind) {
        case qm::Kind::identifier: case qm::Kind::number:
        case qm::Kind::oper: case qm::Kind::text: {
            bool italic = n.kind == qm::Kind::identifier;
            b.metrics = measure(n.text, s, italic);
            if (!std::isfinite(b.metrics.width) || !std::isfinite(b.metrics.ascent) ||
                !std::isfinite(b.metrics.descent) || b.metrics.width < 0 ||
                b.metrics.ascent < 0 || b.metrics.descent < 0)
                throw std::runtime_error("invalid math metrics");
            b.text.push_back({n.text, 0, 0, s, italic});
            break;
        }
        case qm::Kind::row: {
            double x = 0;
            for (std::size_t i = 0; i < n.children.size(); ++i) {
                if (i && (n.children[i].kind == qm::Kind::oper ||
                          n.children[i-1].kind == qm::Kind::oper)) x += s * .12;
                auto a = make(n.children[i], level);
                double w = a.metrics.width;
                place(b, std::move(a), x, 0); x += w;
            }
            break;
        }
        case qm::Kind::fraction: {
            auto a = make(n.children[0], level + 1);
            auto d = make(n.children[1], level + 1);
            bool disp = display && level == 0;
            double axis = value(1, level), thick = value(34, level);
            double ngap = value(disp ? 33 : 32, level);
            double dgap = value(disp ? 36 : 35, level);
            if (thick < 0 || ngap < 0 || dgap < 0)
                throw std::runtime_error("invalid fraction MATH constants");
            double ay = std::max(value(disp ? 29 : 28, level),
                                 axis + thick / 2 + ngap + a.metrics.descent);
            double dy = -std::max(value(disp ? 31 : 30, level),
                                   d.metrics.ascent - axis + thick / 2 + dgap);
            double w = std::max(a.metrics.width, d.metrics.width) + s * .3;
            double ax = (w - a.metrics.width) / 2, dx = (w - d.metrics.width) / 2;
            place(b, std::move(a), ax, ay); place(b, std::move(d), dx, dy);
            b.metrics.width = w;
            b.rules.push_back({0, axis - thick / 2, w, thick});
            b.metrics.ascent = std::max(b.metrics.ascent, axis + thick / 2);
            b.metrics.descent = std::max(b.metrics.descent, -axis + thick / 2);
            break;
        }
        case qm::Kind::sub: case qm::Kind::sup: case qm::Kind::subsup: {
            auto base = make(n.children[0], level);
            double x = base.metrics.width + s * .05;
            double asc = base.metrics.ascent, desc = base.metrics.descent;
            place(b, std::move(base), 0, 0);
            qm::Box sub, sup;
            bool has_sub = n.kind != qm::Kind::sup, has_sup = n.kind != qm::Kind::sub;
            double sub_y = 0, sup_y = 0;
            if (has_sub) {
                sub = make(n.children[1], level + 1);
                sub_y = -std::max({value(4, level), desc + value(6, level),
                                    sub.metrics.ascent - value(5, level)});
            }
            if (has_sup) {
                sup = make(n.children[n.kind == qm::Kind::subsup ? 2 : 1], level + 1);
                sup_y = std::max({value(7, level), asc - value(10, level),
                                  sup.metrics.descent + value(9, level)});
            }
            if (has_sub && has_sup) {
                double gap = sup_y - sup.metrics.descent - (sub_y + sub.metrics.ascent);
                sub_y -= std::max(0.0, value(11, level) - gap);
            }
            if (has_sub) place(b, std::move(sub), x, sub_y);
            if (has_sup) place(b, std::move(sup), x, sup_y);
            break;
        }
        default: throw std::runtime_error("font-aware math construct unsupported");
        }
        return b;
    }
};
}

qm::Box typeset(const qm::Formula& formula, double size, const qm::Measure& measure,
                const MathConstants& constants, std::uint16_t units_per_em) {
    qm::validate(formula.root);
    if (!measure || !std::isfinite(size) || size <= 0 || size > 144 ||
        units_per_em < 16 || units_per_em > 16384 ||
        constants.script_percent_scale_down <= 0 || constants.script_percent_scale_down > 100 ||
        constants.script_script_percent_scale_down <= 0 ||
        constants.script_script_percent_scale_down > 100)
        throw std::runtime_error("invalid font-aware math parameters");
    return Builder{measure, constants, size, double(units_per_em), formula.display}.make(formula.root, 0);
}
} // namespace quotex::math_font
