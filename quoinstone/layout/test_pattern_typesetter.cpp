#ifdef NDEBUG
#undef NDEBUG
#endif
#include "../core/typesetter.h"
#include "../core/parser.h"
#include "../core/tokenizer.h"
#include "../core/expander.h"
#include "../core/page_builder.h"
#include "../fonts/font_manager.h"
#include <cassert>

static std::string text(const quotex::TypesetNode& node) {
    std::string result = node.type == quotex::NodeType::HList ? "" : node.text;
    for (const auto& child : node.children) result += text(*child);
    return result;
}

int main() {
    quotex::FontManager fonts;
    quotex::PageBuilder pages;
    quotex::PageSpec spec;
    spec.width = 1500;
    pages.set_page_spec(spec);
    quotex::Typesetter typesetter(fonts, pages);
    typesetter.set_hyphenation_min_right(2);
    assert(typesetter.hyphenator().load_patterns("en", "ab1cd"));
    quotex::Tokenizer tokenizer;
    quotex::Expander expander;
    quotex::Parser parser(tokenizer, expander);
    tokenizer.set_input("abcd");
    auto ast = parser.parse();
    auto result = typesetter.typeset(*ast);
    assert(result->children.size() == 2);
    assert(text(*result->children[0]) == "ab-");
    assert(text(*result->children[1]) == "cd");

    typesetter.set_hyphenation_min_left(1);
    typesetter.set_hyphenation_language("fr");
    assert(typesetter.hyphenator().load_patterns("fr", "é1abc"));
    tokenizer.set_input("éabc");
    ast = parser.parse();
    assert(ast->children.size() == 4);
    assert(ast->children[0]->text == "é");
    result = typesetter.typeset(*ast);
    assert(result->children.size() == 2);
    assert(text(*result->children[0]) == "é-");
    assert(text(*result->children[1]) == "abc");
}
