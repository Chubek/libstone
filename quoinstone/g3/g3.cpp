#include "g3.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace g3 {

namespace {

struct Pt {
    double x = 0.0;
    double y = 0.0;
};

constexpr double kPi = 3.14159265358979323846;

struct Command {
    enum class Kind {
        Canvas,
        Stroke,
        Fill,
        Line,
        Rect,
        Circle,
        Ellipse,
        Polygon,
        Polyline,
        Arrow,
        Quad,
        Bezier,
        Spline,
        Text,
        Label,
    };
    Kind kind = Kind::Line;
    std::vector<double> nums;
    std::string color; // stroke/fill color, or text anchor
    std::string text;  // text/label payload
};

bool parse_number(const std::string& tok, double& out) {
    if (tok.empty()) return false;
    char* end = nullptr;
    out = std::strtod(tok.c_str(), &end);
    return end != nullptr && *end == '\0';
}

bool parse_color(const std::string& tok, std::string& out) {
    if (tok == "none") {
        out = "none";
        return true;
    }
    if (tok.size() == 7 && tok[0] == '#') {
        for (size_t i = 1; i < 7; ++i) {
            const char c = tok[i];
            const bool hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                             (c >= 'A' && c <= 'F');
            if (!hex) return false;
        }
        out = tok;
        return true;
    }
    return false;
}

// Split a line into whitespace-separated tokens, keeping one
// double-quoted tail (with backslash escapes) as a single token.
std::vector<std::string> tokenize(const std::string& line, std::string& quoted,
                                  bool& has_quoted) {
    std::vector<std::string> toks;
    quoted.clear();
    has_quoted = false;
    size_t i = 0;
    const auto skip = [&] {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
    };
    skip();
    while (i < line.size()) {
        if (line[i] == '"') {
            ++i;
            std::string buf;
            bool closed = false;
            while (i < line.size()) {
                if (line[i] == '\\' && i + 1 < line.size()) {
                    const char e = line[i + 1];
                    if (e == 'n')
                        buf.push_back('\n');
                    else
                        buf.push_back(e);
                    i += 2;
                } else if (line[i] == '"') {
                    ++i;
                    closed = true;
                    break;
                } else {
                    buf.push_back(line[i++]);
                }
            }
            if (!closed) return {};
            quoted = buf;
            has_quoted = true;
            skip();
            if (i != line.size()) return {}; // trailing garbage
            break;
        }
        size_t j = i;
        while (j < line.size() && line[j] != ' ' && line[j] != '\t') ++j;
        toks.push_back(line.substr(i, j - i));
        i = j;
        skip();
    }
    return toks;
}

bool parse_events(const std::string& events, std::vector<Command>& out,
                  std::string& error) {
    std::istringstream in(events);
    std::string line;
    bool header = false;
    size_t lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t s = 0;
        while (s < line.size() && (line[s] == ' ' || line[s] == '\t')) ++s;
        if (s == line.size() || line[s] == '#') continue;
        std::string quoted;
        bool has_quoted = false;
        const std::vector<std::string> toks =
            tokenize(line.substr(s), quoted, has_quoted);
        if (toks.empty() && !has_quoted) {
            error = "line " + std::to_string(lineno) + ": bad quoting";
            return false;
        }
        const std::string& op = toks[0];
        if (!header) {
            if (op != "ezvizz" || toks.size() != 2 || toks[1] != "1") {
                error = "line 1: expected header 'ezvizz 1'";
                return false;
            }
            header = true;
            continue;
        }
        if (op == "end") break;
        Command cmd;
        bool ok = true;
        if (op == "canvas" && toks.size() == 3) {
            cmd.kind = Command::Kind::Canvas;
            double w = 0.0, h = 0.0;
            ok = parse_number(toks[1], w) && parse_number(toks[2], h) && w > 0 &&
                 h > 0;
            cmd.nums = {w, h};
        } else if (op == "stroke" && toks.size() == 3) {
            cmd.kind = Command::Kind::Stroke;
            double w = 0.0;
            ok = parse_color(toks[1], cmd.color) && parse_number(toks[2], w) &&
                 w >= 0;
            cmd.nums = {w};
        } else if (op == "fill" && toks.size() == 2) {
            cmd.kind = Command::Kind::Fill;
            ok = parse_color(toks[1], cmd.color);
        } else if ((op == "line" && toks.size() == 5) ||
                   (op == "rect" && toks.size() == 5) ||
                   (op == "circle" && toks.size() == 4) ||
                   (op == "ellipse" && toks.size() == 5) ||
                   (op == "quad" && toks.size() == 7)) {
            if (op == "line")
                cmd.kind = Command::Kind::Line;
            else if (op == "rect")
                cmd.kind = Command::Kind::Rect;
            else if (op == "circle")
                cmd.kind = Command::Kind::Circle;
            else if (op == "ellipse")
                cmd.kind = Command::Kind::Ellipse;
            else
                cmd.kind = Command::Kind::Quad;
            for (size_t k = 1; k < toks.size() && ok; ++k) {
                double v = 0.0;
                ok = parse_number(toks[k], v);
                cmd.nums.push_back(v);
            }
        } else if (op == "bezier" && toks.size() == 9) {
            cmd.kind = Command::Kind::Bezier;
            for (size_t k = 1; k < toks.size() && ok; ++k) {
                double v = 0.0;
                ok = parse_number(toks[k], v);
                cmd.nums.push_back(v);
            }
        } else if ((op == "polygon" || op == "polyline" || op == "spline") &&
                   toks.size() >= 3 && ((toks.size() - 1) % 2 == 0)) {
            if (op == "polygon")
                cmd.kind = Command::Kind::Polygon;
            else if (op == "polyline")
                cmd.kind = Command::Kind::Polyline;
            else
                cmd.kind = Command::Kind::Spline;
            for (size_t k = 1; k < toks.size() && ok; ++k) {
                double v = 0.0;
                ok = parse_number(toks[k], v);
                cmd.nums.push_back(v);
            }
        } else if (op == "arrow" && toks.size() == 6) {
            cmd.kind = Command::Kind::Arrow;
            for (size_t k = 1; k < toks.size() && ok; ++k) {
                double v = 0.0;
                ok = parse_number(toks[k], v);
                cmd.nums.push_back(v);
            }
            if (ok && cmd.nums[4] <= 0) ok = false;
        } else if (op == "text" && toks.size() == 5 && has_quoted) {
            cmd.kind = Command::Kind::Text;
            double x = 0.0, y = 0.0, size = 0.0;
            ok = parse_number(toks[1], x) && parse_number(toks[2], y) &&
                 parse_number(toks[3], size) && size > 0;
            cmd.nums = {x, y, size};
            cmd.color = toks[4];
            ok = ok && (cmd.color == "start" || cmd.color == "middle" ||
                        cmd.color == "end");
            cmd.text = quoted;
        } else if (op == "label" && toks.size() == 3 && has_quoted) {
            cmd.kind = Command::Kind::Label;
            double x = 0.0, y = 0.0;
            ok = parse_number(toks[1], x) && parse_number(toks[2], y);
            cmd.nums = {x, y};
            cmd.text = quoted;
        } else {
            ok = false;
        }
        if (!ok) {
            error = "line " + std::to_string(lineno) + ": bad '" + op + "' event";
            return false;
        }
        out.push_back(cmd);
    }
    if (!header) {
        error = "missing header 'ezvizz 1'";
        return false;
    }
    return true;
}

struct Style {
    std::string stroke = "#000000";
    double width = 1.0;
    std::string fill = "none";
    double canvas_w = 400.0;
    double canvas_h = 300.0;
};

std::string fmt_num(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4g", v);
    return buf;
}

std::string xml_escape(const std::string& s) {
    std::string out;
    for (const char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::string pdf_escape(const std::string& s) {
    std::string out;
    for (const char c : s) {
        if (c == '(' || c == ')' || c == '\\') out.push_back('\\');
        if (c == '\n')
            out += "\\n";
        else
            out.push_back(c);
    }
    return out;
}

bool hex_to_rgb(const std::string& color, double& r, double& g, double& b) {
    if (color.size() != 7 || color[0] != '#') return false;
    const int v = std::strtol(color.c_str() + 1, nullptr, 16);
    r = ((v >> 16) & 0xFF) / 255.0;
    g = ((v >> 8) & 0xFF) / 255.0;
    b = (v & 0xFF) / 255.0;
    return true;
}

// Catmull-Rom spline through pts, lowered to cubic beziers.
void spline_to_beziers(const std::vector<double>& nums,
                       std::vector<std::vector<double>>& segs) {
    std::vector<Pt> pts;
    for (size_t i = 0; i + 1 < nums.size(); i += 2) {
        pts.push_back({nums[i], nums[i + 1]});
    }
    if (pts.size() < 2) return;
    for (size_t i = 0; i + 1 < pts.size(); ++i) {
        const Pt p0 = i == 0 ? pts[0] : pts[i - 1];
        const Pt p1 = pts[i];
        const Pt p2 = pts[i + 1];
        const Pt p3 = (i + 2 < pts.size()) ? pts[i + 2] : pts.back();
        const Pt c1 = {p1.x + (p2.x - p0.x) / 6.0, p1.y + (p2.y - p0.y) / 6.0};
        const Pt c2 = {p2.x - (p3.x - p1.x) / 6.0, p2.y - (p3.y - p1.y) / 6.0};
        segs.push_back(
            {p1.x, p1.y, c1.x, c1.y, c2.x, c2.y, p2.x, p2.y});
    }
}

Pt cubic_at(Pt p0, Pt c1, Pt c2, Pt p1, double t) {
    const double u = 1.0 - t;
    return {
        u * u * u * p0.x + 3 * u * u * t * c1.x + 3 * u * t * t * c2.x +
            t * t * t * p1.x,
        u * u * u * p0.y + 3 * u * u * t * c1.y + 3 * u * t * t * c2.y +
            t * t * t * p1.y,
    };
}

Pt quad_at(Pt p0, Pt c, Pt p1, double t) {
    const double u = 1.0 - t;
    return {u * u * p0.x + 2 * u * t * c.x + t * t * p1.x,
            u * u * p0.y + 2 * u * t * c.y + t * t * p1.y};
}

// ---- SVG ----

std::string render_svg(const std::vector<Command>& cmds) {
    Style st;
    for (const auto& c : cmds) {
        if (c.kind == Command::Kind::Canvas) {
            st.canvas_w = c.nums[0];
            st.canvas_h = c.nums[1];
        }
    }
    std::string out = "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " +
                      fmt_num(st.canvas_w) + " " + fmt_num(st.canvas_h) +
                      "\">\n<defs>\n";
    // Arrowhead markers, one per stroke color used by arrows. Replay
    // state to collect the colors before emitting markers.
    std::vector<std::string> marker_colors;
    for (const auto& c : cmds) {
        if (c.kind == Command::Kind::Canvas) {
            st.canvas_w = c.nums[0];
            st.canvas_h = c.nums[1];
        } else if (c.kind == Command::Kind::Stroke) {
            st.stroke = c.color;
            st.width = c.nums[0];
        } else if (c.kind == Command::Kind::Arrow) {
            bool known = false;
            for (const auto& k : marker_colors) {
                if (k == st.stroke) {
                    known = true;
                    break;
                }
            }
            if (!known && st.stroke != "none") marker_colors.push_back(st.stroke);
        }
    }
    for (const auto& col : marker_colors) {
        std::string id = "ah";
        for (const char ch : col) {
            if (ch != '#') id.push_back(ch);
        }
        out += "<marker id=\"" + id +
               "\" markerWidth=\"8\" markerHeight=\"8\" refX=\"6\" refY=\"3\" "
               "orient=\"auto\"><path d=\"M0,0 L6,3 L0,6 z\" fill=\"" + col +
               "\"/></marker>\n";
    }
    out += "</defs>\n";
    const auto marker_id = [](const std::string& col) {
        std::string id = "ah";
        for (const char ch : col) {
            if (ch != '#') id.push_back(ch);
        }
        return id;
    };
    const auto paint = [&](const Style& s) {
        return " stroke=\"" + s.stroke + "\" stroke-width=\"" +
               fmt_num(s.width) + "\" fill=\"" + s.fill + "\"";
    };
    st = Style();
    for (const auto& c : cmds) {
        if (c.kind == Command::Kind::Canvas) {
            st.canvas_w = c.nums[0];
            st.canvas_h = c.nums[1];
        } else if (c.kind == Command::Kind::Stroke) {
            st.stroke = c.color;
            st.width = c.nums[0];
        } else if (c.kind == Command::Kind::Fill) {
            st.fill = c.color;
        } else if (c.kind == Command::Kind::Line) {
            out += "<line x1=\"" + fmt_num(c.nums[0]) + "\" y1=\"" +
                   fmt_num(c.nums[1]) + "\" x2=\"" + fmt_num(c.nums[2]) +
                   "\" y2=\"" + fmt_num(c.nums[3]) + "\"" + paint(st) + "/>\n";
        } else if (c.kind == Command::Kind::Rect) {
            out += "<rect x=\"" + fmt_num(c.nums[0]) + "\" y=\"" +
                   fmt_num(c.nums[1]) + "\" width=\"" + fmt_num(c.nums[2]) +
                   "\" height=\"" + fmt_num(c.nums[3]) + "\"" + paint(st) +
                   "/>\n";
        } else if (c.kind == Command::Kind::Circle) {
            out += "<circle cx=\"" + fmt_num(c.nums[0]) + "\" cy=\"" +
                   fmt_num(c.nums[1]) + "\" r=\"" + fmt_num(c.nums[2]) + "\"" +
                   paint(st) + "/>\n";
        } else if (c.kind == Command::Kind::Ellipse) {
            out += "<ellipse cx=\"" + fmt_num(c.nums[0]) + "\" cy=\"" +
                   fmt_num(c.nums[1]) + "\" rx=\"" + fmt_num(c.nums[2]) +
                   "\" ry=\"" + fmt_num(c.nums[3]) + "\"" + paint(st) + "/>\n";
        } else if (c.kind == Command::Kind::Polygon) {
            std::string pts;
            for (size_t k = 0; k + 1 < c.nums.size(); k += 2) {
                if (!pts.empty()) pts.push_back(' ');
                pts += fmt_num(c.nums[k]) + "," + fmt_num(c.nums[k + 1]);
            }
            out += "<polygon points=\"" + pts + "\"" + paint(st) + "/>\n";
        } else if (c.kind == Command::Kind::Polyline) {
            std::string pts;
            for (size_t k = 0; k + 1 < c.nums.size(); k += 2) {
                if (!pts.empty()) pts.push_back(' ');
                pts += fmt_num(c.nums[k]) + "," + fmt_num(c.nums[k + 1]);
            }
            out += "<polyline points=\"" + pts + "\" fill=\"none\" stroke=\"" +
                   st.stroke + "\" stroke-width=\"" + fmt_num(st.width) +
                   "\"/>\n";
        } else if (c.kind == Command::Kind::Arrow) {
            std::string extra;
            if (st.stroke != "none") {
                extra = " marker-end=\"url(#" + marker_id(st.stroke) + ")\"";
            }
            out += "<line x1=\"" + fmt_num(c.nums[0]) + "\" y1=\"" +
                   fmt_num(c.nums[1]) + "\" x2=\"" + fmt_num(c.nums[2]) +
                   "\" y2=\"" + fmt_num(c.nums[3]) + "\"" + paint(st) + extra +
                   "/>\n";
        } else if (c.kind == Command::Kind::Quad) {
            out += "<path d=\"M" + fmt_num(c.nums[0]) + "," +
                   fmt_num(c.nums[1]) + " Q" + fmt_num(c.nums[2]) + "," +
                   fmt_num(c.nums[3]) + " " + fmt_num(c.nums[4]) + "," +
                   fmt_num(c.nums[5]) + "\"" + paint(st) +
                   " fill=\"none\"/>\n";
        } else if (c.kind == Command::Kind::Bezier) {
            out += "<path d=\"M" + fmt_num(c.nums[0]) + "," +
                   fmt_num(c.nums[1]) + " C" + fmt_num(c.nums[2]) + "," +
                   fmt_num(c.nums[3]) + " " + fmt_num(c.nums[4]) + "," +
                   fmt_num(c.nums[5]) + " " + fmt_num(c.nums[6]) + "," +
                   fmt_num(c.nums[7]) + "\"" + paint(st) +
                   " fill=\"none\"/>\n";
        } else if (c.kind == Command::Kind::Spline) {
            std::vector<std::vector<double>> segs;
            spline_to_beziers(c.nums, segs);
            std::string d = "M" + fmt_num(c.nums[0]) + "," + fmt_num(c.nums[1]);
            for (const auto& s : segs) {
                d += " C" + fmt_num(s[2]) + "," + fmt_num(s[3]) + " " +
                     fmt_num(s[4]) + "," + fmt_num(s[5]) + " " +
                     fmt_num(s[6]) + "," + fmt_num(s[7]);
            }
            out += "<path d=\"" + d + "\"" + paint(st) + " fill=\"none\"/>\n";
        } else if (c.kind == Command::Kind::Text) {
            std::string anchor = "start";
            if (c.color == "middle")
                anchor = "middle";
            else if (c.color == "end")
                anchor = "end";
            out += "<text x=\"" + fmt_num(c.nums[0]) + "\" y=\"" +
                   fmt_num(c.nums[1]) + "\" font-size=\"" +
                   fmt_num(c.nums[2]) + "\" text-anchor=\"" + anchor +
                   "\" fill=\"" + (st.fill != "none" ? st.fill : st.stroke) +
                   "\">" + xml_escape(c.text) + "</text>\n";
        } else if (c.kind == Command::Kind::Label) {
            out += "<circle cx=\"" + fmt_num(c.nums[0]) + "\" cy=\"" +
                   fmt_num(c.nums[1]) + "\" r=\"1.5\" fill=\"" + st.stroke +
                   "\"/>\n<text x=\"" + fmt_num(c.nums[0] + 4) + "\" y=\"" +
                   fmt_num(c.nums[1] + 4) +
                   "\" font-size=\"10\" text-anchor=\"start\" fill=\"" +
                   st.stroke + "\">" + xml_escape(c.text) + "</text>\n";
        }
    }
    out += "</svg>\n";
    return out;
}

// ---- PDF content stream ----

std::string render_pdf(const std::vector<Command>& cmds) {
    Style st;
    for (const auto& c : cmds) {
        if (c.kind == Command::Kind::Canvas) {
            st.canvas_w = c.nums[0];
            st.canvas_h = c.nums[1];
        }
    }
    std::string out = "q\n1 0 0 -1 0 " + fmt_num(st.canvas_h) + " cm\n";
    const auto use_stroke = [&] {
        double r = 0.0, g = 0.0, b = 0.0;
        if (st.stroke != "none" && hex_to_rgb(st.stroke, r, g, b)) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.4g %.4g %.4g RG\n", r, g, b);
            out += buf;
        }
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.4g w\n", st.width);
            out += buf;
        }
    };
    const auto use_fill = [&] {
        double r = 0.0, g = 0.0, b = 0.0;
        if (st.fill != "none" && hex_to_rgb(st.fill, r, g, b)) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.4g %.4g %.4g rg\n", r, g, b);
            out += buf;
        }
    };
    const auto paint_op = [&]() -> std::string {
        return st.fill != "none" ? "B" : "S";
    };
    st = Style();
    for (const auto& c : cmds) {
        if (c.kind == Command::Kind::Canvas) {
            st.canvas_w = c.nums[0];
            st.canvas_h = c.nums[1];
        } else if (c.kind == Command::Kind::Stroke) {
            st.stroke = c.color;
            st.width = c.nums[0];
        } else if (c.kind == Command::Kind::Fill) {
            st.fill = c.color;
        } else if (c.kind == Command::Kind::Line ||
                   c.kind == Command::Kind::Arrow) {
            use_stroke();
            out += fmt_num(c.nums[0]) + " " + fmt_num(c.nums[1]) + " m " +
                   fmt_num(c.nums[2]) + " " + fmt_num(c.nums[3]) + " l S\n";
            if (c.kind == Command::Kind::Arrow) {
                const double dx = c.nums[2] - c.nums[0];
                const double dy = c.nums[3] - c.nums[1];
                const double len = std::sqrt(dx * dx + dy * dy);
                if (len > 0) {
                    const double ux = dx / len;
                    const double uy = dy / len;
                    const double s = c.nums[4];
                    const double a = 0.42; // ~25 degrees
                    const double ca = std::cos(a);
                    const double sa = std::sin(a);
                    for (int side = -1; side <= 1; side += 2) {
                        const double hx = c.nums[2] -
                                          s * (ux * ca - side * uy * sa);
                        const double hy = c.nums[3] -
                                          s * (uy * ca + side * ux * sa);
                        out += fmt_num(c.nums[2]) + " " + fmt_num(c.nums[3]) +
                               " m " + fmt_num(hx) + " " + fmt_num(hy) +
                               " l S\n";
                    }
                }
            }
        } else if (c.kind == Command::Kind::Rect) {
            use_stroke();
            use_fill();
            out += fmt_num(c.nums[0]) + " " + fmt_num(c.nums[1]) + " " +
                   fmt_num(c.nums[2]) + " " + fmt_num(c.nums[3]) + " re " +
                   paint_op() + "\n";
        } else if (c.kind == Command::Kind::Circle ||
                   c.kind == Command::Kind::Ellipse) {
            const double rx =
                c.kind == Command::Kind::Circle ? c.nums[2] : c.nums[2];
            const double ry =
                c.kind == Command::Kind::Circle ? c.nums[2] : c.nums[3];
            const double k = 0.5523;
            use_stroke();
            use_fill();
            out += fmt_num(c.nums[0] + rx) + " " + fmt_num(c.nums[1]) + " m\n";
            out += fmt_num(c.nums[0] + rx) + " " + fmt_num(c.nums[1] + k * ry) +
                   " " + fmt_num(c.nums[0] + k * rx) + " " +
                   fmt_num(c.nums[1] + ry) + " " + fmt_num(c.nums[0]) + " " +
                   fmt_num(c.nums[1] + ry) + " c\n";
            out += fmt_num(c.nums[0] - k * rx) + " " +
                   fmt_num(c.nums[1] + ry) + " " + fmt_num(c.nums[0] - rx) +
                   " " + fmt_num(c.nums[1] + k * ry) + " " +
                   fmt_num(c.nums[0] - rx) + " " + fmt_num(c.nums[1]) + " c\n";
            out += fmt_num(c.nums[0] - rx) + " " +
                   fmt_num(c.nums[1] - k * ry) + " " +
                   fmt_num(c.nums[0] - k * rx) + " " +
                   fmt_num(c.nums[1] - ry) + " " + fmt_num(c.nums[0]) + " " +
                   fmt_num(c.nums[1] - ry) + " c\n";
            out += fmt_num(c.nums[0] + k * rx) + " " +
                   fmt_num(c.nums[1] - ry) + " " + fmt_num(c.nums[0] + rx) +
                   " " + fmt_num(c.nums[1] - k * ry) + " " +
                   fmt_num(c.nums[0] + rx) + " " + fmt_num(c.nums[1]) +
                   " c " + paint_op() + "\n";
        } else if (c.kind == Command::Kind::Polygon ||
                   c.kind == Command::Kind::Polyline) {
            if (c.nums.size() < 2) continue;
            use_stroke();
            use_fill();
            out += fmt_num(c.nums[0]) + " " + fmt_num(c.nums[1]) + " m\n";
            for (size_t k = 2; k + 1 < c.nums.size(); k += 2) {
                out += fmt_num(c.nums[k]) + " " + fmt_num(c.nums[k + 1]) +
                       " l\n";
            }
            if (c.kind == Command::Kind::Polygon) {
                out += "h " + paint_op() + "\n";
            } else {
                out += "S\n";
            }
        } else if (c.kind == Command::Kind::Quad) {
            use_stroke();
            // Quadratic as cubic: c1 = p0 + 2/3(c-p0), c2 = p1 + 2/3(c-p1).
            const double c1x = c.nums[0] + 2.0 / 3.0 * (c.nums[2] - c.nums[0]);
            const double c1y = c.nums[1] + 2.0 / 3.0 * (c.nums[3] - c.nums[1]);
            const double c2x = c.nums[4] + 2.0 / 3.0 * (c.nums[2] - c.nums[4]);
            const double c2y = c.nums[5] + 2.0 / 3.0 * (c.nums[3] - c.nums[5]);
            out += fmt_num(c.nums[0]) + " " + fmt_num(c.nums[1]) + " m " +
                   fmt_num(c1x) + " " + fmt_num(c1y) + " " + fmt_num(c2x) +
                   " " + fmt_num(c2y) + " " + fmt_num(c.nums[4]) + " " +
                   fmt_num(c.nums[5]) + " c S\n";
        } else if (c.kind == Command::Kind::Bezier) {
            use_stroke();
            out += fmt_num(c.nums[0]) + " " + fmt_num(c.nums[1]) + " m " +
                   fmt_num(c.nums[2]) + " " + fmt_num(c.nums[3]) + " " +
                   fmt_num(c.nums[4]) + " " + fmt_num(c.nums[5]) + " " +
                   fmt_num(c.nums[6]) + " " + fmt_num(c.nums[7]) + " c S\n";
        } else if (c.kind == Command::Kind::Spline) {
            std::vector<std::vector<double>> segs;
            spline_to_beziers(c.nums, segs);
            if (segs.empty()) continue;
            use_stroke();
            out += fmt_num(segs[0][0]) + " " + fmt_num(segs[0][1]) + " m\n";
            for (const auto& s : segs) {
                out += fmt_num(s[2]) + " " + fmt_num(s[3]) + " " +
                       fmt_num(s[4]) + " " + fmt_num(s[5]) + " " +
                       fmt_num(s[6]) + " " + fmt_num(s[7]) + " c\n";
            }
            out += "S\n";
        } else if (c.kind == Command::Kind::Text ||
                   c.kind == Command::Kind::Label) {
            double r = 0.0, g = 0.0, b = 0.0;
            const std::string& col = st.fill != "none" ? st.fill : st.stroke;
            if (col != "none" && hex_to_rgb(col, r, g, b)) {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "%.4g %.4g %.4g rg\n", r, g,
                              b);
                out += buf;
            }
            const double size =
                c.kind == Command::Kind::Text ? c.nums[2] : 10.0;
            char buf[64];
            std::snprintf(buf, sizeof(buf), "BT /F1 %.4g Tf ", size);
            out += buf;
            out += fmt_num(c.nums[0]) + " " + fmt_num(c.nums[1]) + " Td (" +
                   pdf_escape(c.text) + ") Tj ET\n";
        }
    }
    out += "Q\n";
    return out;
}

// ---- ASCII text ----

struct Raster {
    int cols;
    int rows;
    double w = 400.0;
    double h = 300.0;
    std::vector<std::string> grid;
    Raster(int c, int r) : cols(c), rows(r), grid(static_cast<size_t>(r),
                                                 std::string(static_cast<size_t>(c), ' ')) {}
    void dot(double x, double y, char ch) {
        const int cx = static_cast<int>(std::lround(x / w * (cols - 1)));
        const int cy = static_cast<int>(std::lround(y / h * (rows - 1)));
        if (cx < 0 || cx >= cols || cy < 0 || cy >= rows) return;
        grid[static_cast<size_t>(cy)][static_cast<size_t>(cx)] = ch;
    }
    void line(Pt a, Pt b, char ch) {
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const int steps =
            static_cast<int>(std::ceil(std::hypot(dx / w * cols,
                                                  dy / h * rows) * 2.0)) +
            1;
        for (int i = 0; i <= steps; ++i) {
            const double t = steps == 0 ? 0.0 : static_cast<double>(i) / steps;
            dot(a.x + dx * t, a.y + dy * t, ch);
        }
    }
    void text(double x, double y, const std::string& s) {
        int cx = static_cast<int>(std::lround(x / w * (cols - 1)));
        const int cy = static_cast<int>(std::lround(y / h * (rows - 1)));
        for (const char c : s) {
            if (c == '\n') continue;
            if (cx >= 0 && cx < cols && cy >= 0 && cy < rows) {
                grid[static_cast<size_t>(cy)][static_cast<size_t>(cx)] = c;
            }
            ++cx;
        }
    }
};

std::string render_text(const std::vector<Command>& cmds) {
    Raster ras(72, 20);
    for (const auto& c : cmds) {
        if (c.kind == Command::Kind::Canvas) {
            ras.w = c.nums[0];
            ras.h = c.nums[1];
        }
    }
    for (const auto& c : cmds) {
        switch (c.kind) {
            case Command::Kind::Line:
                ras.line({c.nums[0], c.nums[1]}, {c.nums[2], c.nums[3]}, '#');
                break;
            case Command::Kind::Arrow: {
                ras.line({c.nums[0], c.nums[1]}, {c.nums[2], c.nums[3]}, '#');
                const double dx = c.nums[2] - c.nums[0];
                const double dy = c.nums[3] - c.nums[1];
                char head = '*';
                if (std::fabs(dx) >= std::fabs(dy)) {
                    head = dx >= 0 ? '>' : '<';
                } else {
                    head = dy >= 0 ? 'v' : '^';
                }
                ras.dot(c.nums[2], c.nums[3], head);
                break;
            }
            case Command::Kind::Rect: {
                const Pt a{c.nums[0], c.nums[1]};
                const Pt b{c.nums[0] + c.nums[2], c.nums[1]};
                const Pt d{c.nums[0], c.nums[1] + c.nums[3]};
                const Pt e{c.nums[0] + c.nums[2], c.nums[1] + c.nums[3]};
                ras.line(a, b, '#');
                ras.line(b, e, '#');
                ras.line(e, d, '#');
                ras.line(d, a, '#');
                break;
            }
            case Command::Kind::Circle:
            case Command::Kind::Ellipse: {
                const double rx =
                    c.kind == Command::Kind::Circle ? c.nums[2] : c.nums[2];
                const double ry =
                    c.kind == Command::Kind::Circle ? c.nums[2] : c.nums[3];
                for (int i = 0; i < 48; ++i) {
                    const double a0 = i * 2 * kPi / 48.0;
                    const double a1 = (i + 1) * 2 * kPi / 48.0;
                    ras.line({c.nums[0] + rx * std::cos(a0),
                              c.nums[1] + ry * std::sin(a0)},
                             {c.nums[0] + rx * std::cos(a1),
                              c.nums[1] + ry * std::sin(a1)},
                             '#');
                }
                break;
            }
            case Command::Kind::Polygon:
            case Command::Kind::Polyline: {
                for (size_t k = 0; k + 3 < c.nums.size(); k += 2) {
                    ras.line({c.nums[k], c.nums[k + 1]},
                             {c.nums[k + 2], c.nums[k + 3]}, '#');
                }
                if (c.kind == Command::Kind::Polygon && c.nums.size() >= 4) {
                    const size_t n = c.nums.size();
                    ras.line({c.nums[n - 2], c.nums[n - 1]},
                             {c.nums[0], c.nums[1]}, '#');
                }
                break;
            }
            case Command::Kind::Quad: {
                Pt prev{c.nums[0], c.nums[1]};
                for (int i = 1; i <= 16; ++i) {
                    const Pt cur = quad_at({c.nums[0], c.nums[1]},
                                           {c.nums[2], c.nums[3]},
                                           {c.nums[4], c.nums[5]},
                                           static_cast<double>(i) / 16.0);
                    ras.line(prev, cur, '#');
                    prev = cur;
                }
                break;
            }
            case Command::Kind::Bezier: {
                Pt prev{c.nums[0], c.nums[1]};
                for (int i = 1; i <= 20; ++i) {
                    const Pt cur = cubic_at(
                        {c.nums[0], c.nums[1]}, {c.nums[2], c.nums[3]},
                        {c.nums[4], c.nums[5]}, {c.nums[6], c.nums[7]},
                        static_cast<double>(i) / 20.0);
                    ras.line(prev, cur, '#');
                    prev = cur;
                }
                break;
            }
            case Command::Kind::Spline: {
                std::vector<std::vector<double>> segs;
                spline_to_beziers(c.nums, segs);
                for (const auto& s : segs) {
                    Pt prev{s[0], s[1]};
                    for (int i = 1; i <= 12; ++i) {
                        const Pt cur = cubic_at(
                            {s[0], s[1]}, {s[2], s[3]}, {s[4], s[5]},
                            {s[6], s[7]}, static_cast<double>(i) / 12.0);
                        ras.line(prev, cur, '#');
                        prev = cur;
                    }
                }
                break;
            }
            case Command::Kind::Text:
            case Command::Kind::Label:
                ras.text(c.nums[0], c.nums[1], c.text);
                break;
            default:
                break;
        }
    }
    std::string out;
    for (const auto& row : ras.grid) {
        // Trim trailing blanks for a tidy block.
        size_t end = row.find_last_not_of(' ');
        out += (end == std::string::npos ? "" : row.substr(0, end + 1));
        out.push_back('\n');
    }
    return out;
}

} // namespace

bool has_backend(const std::string& backend) {
    return backend == "svg" || backend == "pdf" || backend == "text";
}

RenderResult render(const std::string& events, const std::string& backend) {
    RenderResult result;
    if (!has_backend(backend)) {
        result.error =
            "g3: unknown backend '" + backend + "' (want svg, pdf, text)";
        return result;
    }
    std::vector<Command> cmds;
    if (!parse_events(events, cmds, result.error)) {
        result.error = "g3: " + result.error;
        return result;
    }
    if (backend == "svg") {
        result.output = render_svg(cmds);
    } else if (backend == "pdf") {
        result.output = render_pdf(cmds);
    } else {
        result.output = render_text(cmds);
    }
    result.ok = true;
    return result;
}

} // namespace g3
