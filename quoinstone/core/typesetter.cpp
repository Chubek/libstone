#include "typesetter.h"
#include "parser.h"
#include "../fonts/font_manager.h"
#include "page_builder.h"
#include "../layout/smt_line_break.h"
#include <algorithm>
#include <cctype>
#include <limits>
#include "../../third_party/utf8proc/utf8proc.h"

namespace quotex {

namespace {

std::unique_ptr<TypesetNode> clone_node(const TypesetNode& node) {
    auto out = std::make_unique<TypesetNode>();
    out->type = node.type;
    out->text = node.text;
    out->value = node.value;
    for (const auto& child : node.children) {
        out->children.push_back(clone_node(*child));
    }
    return out;
}

} // namespace

Typesetter::Typesetter(FontManager& font_mgr, PageBuilder& page_builder)
    : font_mgr_(font_mgr), page_builder_(page_builder) {}

std::unique_ptr<TypesetNode> Typesetter::typeset(const AstNode& ast) {
    return convert(ast, true);
}

std::unique_ptr<TypesetNode> Typesetter::typeset_fragment(const AstNode& ast) {
    return convert(ast, false);
}

std::unique_ptr<TypesetNode> Typesetter::convert(const AstNode& ast, bool layout) {
    auto node = std::make_unique<TypesetNode>();
    switch (ast.kind) {
        case NodeKind::Group: node->type = NodeType::VList; break;
        case NodeKind::Character: node->type = NodeType::Glyph; break;
        case NodeKind::Space: node->type = NodeType::Glue; break;
        case NodeKind::MathShift: node->type = NodeType::Math; break;
        case NodeKind::AlignmentTab: node->type = NodeType::Boundary; break;
        case NodeKind::Parameter: node->type = NodeType::Mark; break;
        case NodeKind::Superscript: node->type = NodeType::Dir; break;
        case NodeKind::Subscript: node->type = NodeType::Dir; break;
        default: node->type = NodeType::Whatsit; break;
    }
    node->text = ast.text;
    for (const auto& child : ast.children) {
        auto converted = convert(*child, layout);
        if (converted) node->children.push_back(std::move(converted));
    }
    if (layout && ast.kind == NodeKind::Group && ast.text == "document") {
        layout_document(*node);
    }
    return node;
}

void Typesetter::layout_document(TypesetNode& document) {
    auto lines = break_paragraph(document.children);
    if (!lines.empty()) document.children = std::move(lines);
}

void Typesetter::set_mode(Mode mode) { mode_ = mode; }
Mode Typesetter::current_mode() const { return mode_; }

std::vector<std::unique_ptr<TypesetNode>> Typesetter::break_paragraph(
    const std::vector<std::unique_ptr<TypesetNode>>& nodes) {
    using namespace layout;
    const auto spec = page_builder_.page_spec();
    const int64_t width = static_cast<int64_t>(spec.width) - spec.left_margin - spec.right_margin;
    if (width <= 0 || nodes.empty()) return {};

    std::vector<uint32_t> codepoints(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = nodes[i];
        if (!n || !n->children.empty() ||
            (n->type != NodeType::Glyph && n->type != NodeType::Glue))
            return {};
        if (n->type == NodeType::Glyph) {
            utf8proc_int32_t cp;
            auto len = utf8proc_iterate(reinterpret_cast<const utf8proc_uint8_t*>(n->text.data()),
                                       n->text.size(), &cp);
            if (len <= 0 || static_cast<size_t>(len) != n->text.size()) return {};
            codepoints[i] = static_cast<uint32_t>(cp);
        }
    }
    if (nodes.size() > 4096) return {};
    auto fonts = font_mgr_.available_fonts();
    std::sort(fonts.begin(), fonts.end());
    const std::string family = fonts.empty() ? "" : fonts.front();
    auto glyph_width = [&](uint32_t c) -> int64_t {
        return std::max<int64_t>(0, font_mgr_.glyph_width(family, c).value_or(500));
    };
    std::vector<int64_t> prefix(nodes.size() + 1, 0);
    for (size_t i = 0; i < nodes.size(); ++i) {
        const auto& n = *nodes[i];
        const auto w = n.value > 0 ? n.value :
            glyph_width(n.type == NodeType::Glue ? ' ' : codepoints[i]);
        prefix[i + 1] = prefix[i] + w;
    }
    std::vector<Breakpoint> points{{0, BreakKind::start}};
    for (size_t i = 0; i < nodes.size();) {
        if (nodes[i]->type == NodeType::Glue) {
            size_t end = i + 1;
            while (end < nodes.size() && nodes[end]->type == NodeType::Glue) ++end;
            if (i > 0 && end < nodes.size()) points.push_back({end, BreakKind::ordinary});
            i = end;
        } else if (utf8proc_category(codepoints[i]) >= UTF8PROC_CATEGORY_LU &&
                   utf8proc_category(codepoints[i]) <= UTF8PROC_CATEGORY_LO) {
            size_t end = i;
            std::string word;
            std::vector<size_t> boundaries{0};
            while (end < nodes.size() && nodes[end]->type == NodeType::Glyph) {
                auto category = utf8proc_category(codepoints[end]);
                if (!((category >= UTF8PROC_CATEGORY_LU && category <= UTF8PROC_CATEGORY_LO) ||
                      (category >= UTF8PROC_CATEGORY_MN && category <= UTF8PROC_CATEGORY_ME))) break;
                word += nodes[end++]->text;
                boundaries.push_back(word.size());
            }
            auto offsets = hyphenator_.hyphenate(word, language_);
            std::sort(offsets.begin(), offsets.end());
            for (int off : offsets) {
                if (off <= 0 || static_cast<size_t>(off) >= word.size()) continue;
                auto boundary = std::lower_bound(boundaries.begin(), boundaries.end(), static_cast<size_t>(off));
                if (boundary == boundaries.end() || *boundary != static_cast<size_t>(off)) continue;
                size_t index = i + static_cast<size_t>(boundary - boundaries.begin());
                auto category = utf8proc_category(codepoints[index]);
                if (category >= UTF8PROC_CATEGORY_MN && category <= UTF8PROC_CATEGORY_ME) continue;
                if (points.empty() || index > points.back().offset)
                    points.push_back({index, BreakKind::hyphen});
            }
            i = end;
        } else ++i;
    }
    points.push_back({nodes.size(), BreakKind::end});
    if (points.size() > 256) return {};
    std::vector<Line> candidates;
    for (size_t a = 0; a + 1 < points.size(); ++a) {
        for (size_t b = a + 1; b < points.size(); ++b) {
            size_t start = points[a].offset, end = points[b].offset;
            while (start < end && nodes[start]->type == NodeType::Glue) ++start;
            while (end > start && nodes[end - 1]->type == NodeType::Glue) --end;
            if (start == end) continue;
            int64_t w = prefix[end] - prefix[start];
            if (points[b].kind == BreakKind::hyphen) w += glyph_width('-');
            // Count lines and prefer full lines, without overflowing on large dimensions.
            const uint64_t slack = w < width ? static_cast<uint64_t>((width - w) / 500) : 0;
            const uint64_t bounded = std::min<uint64_t>(slack, 1000000);
            const uint64_t cost = 1 + (b + 1 == points.size() ? 0 : bounded * bounded) +
                                  (points[b].kind == BreakKind::hyphen ? 100 : 0);
            candidates.push_back({a, b, w, cost});
        }
    }
    const auto result = break_lines(points, candidates, width);
    if (result.status != Status::success) return {};
    std::vector<std::unique_ptr<TypesetNode>> lines;
    for (auto index : result.lines) {
        const auto& edge = candidates[index];
        size_t start = points[edge.from].offset, end = points[edge.to].offset;
        while (start < end && nodes[start]->type == NodeType::Glue) ++start;
        while (end > start && nodes[end - 1]->type == NodeType::Glue) --end;
        auto line = std::make_unique<TypesetNode>();
        line->type = NodeType::HList;
        for (size_t i = start; i < end; ++i) line->children.push_back(clone_node(*nodes[i]));
        if (points[edge.to].kind == BreakKind::hyphen) {
            auto hyphen = std::make_unique<TypesetNode>();
            hyphen->type = NodeType::Glyph;
            hyphen->text = "-";
            hyphen->value = static_cast<int32_t>(glyph_width('-'));
            line->children.push_back(std::move(hyphen));
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

void Typesetter::set_hyphenation_min_left(int n) { min_left_ = std::max(0, n); hyphenator_.set_min_left(min_left_); }
void Typesetter::set_hyphenation_min_right(int n) { min_right_ = std::max(0, n); hyphenator_.set_min_right(min_right_); }

} // namespace quotex
