#ifndef QUOTEX_CORE_TYPESETTER_H
#define QUOTEX_CORE_TYPESETTER_H

#include <vector>
#include <memory>
#include <cstdint>
#include <string>
#include "hyphenation.h"

namespace quotex {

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

    // Independent conversion and document-wide finishing, used by file builds.
    std::unique_ptr<TypesetNode> typeset_fragment(const AstNode& ast);
    void layout_document(TypesetNode& document);

    // Set current mode
    void set_mode(Mode mode);
    Mode current_mode() const;

    // Break a simple UTF-8 glyph/glue paragraph using the current page width. Returns
    // empty on unsupported input, infeasibility, or solver uncertainty.
    std::vector<std::unique_ptr<TypesetNode>> break_paragraph(
        const std::vector<std::unique_ptr<TypesetNode>>& nodes);

    // Hyphenation
    void set_hyphenation_min_left(int n);
    void set_hyphenation_min_right(int n);
    void set_hyphenation_language(std::string language) { language_ = std::move(language); }
    Hyphenator& hyphenator() { return hyphenator_; }

private:
    std::unique_ptr<TypesetNode> convert(const AstNode& ast, bool layout);
    FontManager& font_mgr_;
    PageBuilder& page_builder_;
    Mode mode_ = Mode::Vertical;
    int min_left_ = 2;
    int min_right_ = 3;
    Hyphenator hyphenator_;
    std::string language_ = "en";
};

} // namespace quotex

#endif
