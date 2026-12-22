#ifndef DOMTEX_CORE_TYPESETTER_H
#define DOMTEX_CORE_TYPESETTER_H

#include <vector>
#include <memory>
#include <cstdint>
#include <string>

namespace domtex {

struct AstNode;
class FontManager;
class PageBuilder;

// Typesetting modes
enum class Mode {
    Vertical,
    Horizontal,
    Math,
    RestrictedHorizontal,
    DisplayMath,
    InternalVertical,
    InternalHorizontal,
};

// Node types for the typesetting node list
enum class NodeType {
    HList,
    VList,
    Rule,
    Glue,
    Kern,
    Penalty,
    Glyph,
    Ligature,
    Disc,
    Math,
    Whatsit,
    Mark,
    Insert,
    Adjust,
    Boundary,
    LocalPar,
    Dir,
};

struct TypesetNode {
    NodeType type;
    std::string text;
    int32_t value = 0;
    std::vector<std::unique_ptr<TypesetNode>> children;
};

class Typesetter {
public:
    Typesetter(FontManager& font_mgr, PageBuilder& page_builder);

    // Convert AST to typeset node list
    std::unique_ptr<TypesetNode> typeset(const AstNode& ast);

    // Set current mode
    void set_mode(Mode mode);
    Mode current_mode() const;

    // Break a paragraph into lines
    std::vector<std::unique_ptr<TypesetNode>> break_paragraph(
        const std::vector<std::unique_ptr<TypesetNode>>& nodes);

    // Hyphenation
    void set_hyphenation_min_left(int n);
    void set_hyphenation_min_right(int n);

private:
    FontManager& font_mgr_;
    PageBuilder& page_builder_;
    Mode mode_ = Mode::Vertical;
    int min_left_ = 2;
    int min_right_ = 3;
};

} // namespace domtex

#endif
