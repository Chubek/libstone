#include "typesetter.h"
#include "parser.h"
#include "../fonts/font_manager.h"
#include "page_builder.h"
#include <algorithm>

namespace domtex {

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
        auto converted = typeset(*child);
        if (converted) node->children.push_back(std::move(converted));
    }
    return node;
}

void Typesetter::set_mode(Mode mode) { mode_ = mode; }
Mode Typesetter::current_mode() const { return mode_; }

std::vector<std::unique_ptr<TypesetNode>> Typesetter::break_paragraph(
    const std::vector<std::unique_ptr<TypesetNode>>& nodes) {
    std::vector<std::unique_ptr<TypesetNode>> lines;
    std::unique_ptr<TypesetNode> current;
    for (const auto& node : nodes) {
        if (!node) continue;
        if (node->type == NodeType::Glue) {
            if (current && !current->children.empty()) {
                lines.push_back(std::move(current));
            }
            current = std::make_unique<TypesetNode>();
            current->type = NodeType::HList;
            continue;
        }
        if (!current) {
            current = std::make_unique<TypesetNode>();
            current->type = NodeType::HList;
        }
        current->children.push_back(clone_node(*node));
    }
    if (current && !current->children.empty()) lines.push_back(std::move(current));
    return lines;
}

void Typesetter::set_hyphenation_min_left(int n) { min_left_ = std::max(0, n); }
void Typesetter::set_hyphenation_min_right(int n) { min_right_ = std::max(0, n); }

} // namespace domtex
