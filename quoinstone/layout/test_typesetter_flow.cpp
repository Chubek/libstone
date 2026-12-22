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

using namespace quotex;

static std::string text(const TypesetNode& n) {
    std::string result = n.type == NodeType::HList || n.type == NodeType::VList ? "" : n.text;
    for (const auto& child : n.children) result += text(*child);
    return result;
}

int main() {
    FontManager fonts;
    PageBuilder pages;
    PageSpec spec;
    spec.width = 1500;
    pages.set_page_spec(spec);
    Typesetter typesetter(fonts, pages);
    typesetter.hyphenator().set_exception("abcd", {2});
    Tokenizer tokenizer;
    Expander expander;
    Parser parser(tokenizer, expander);
    tokenizer.set_input("abcd");
    auto ast = parser.parse();
    auto result = typesetter.typeset(*ast);
    assert(result->children.size() == 2);
    assert(result->children[0]->type == NodeType::HList);
    assert(text(*result->children[0]) == "ab-");
    assert(text(*result->children[1]) == "cd");
    spec.width = 2000;
    pages.set_page_spec(spec);
    result = typesetter.typeset(*ast);
    assert(result->children.size() == 1 && text(*result->children[0]) == "abcd");
    spec.width = 500;
    pages.set_page_spec(spec);
    result = typesetter.typeset(*ast);
    assert(result->children.size() == 4); // no layout: original nodes retained
    tokenizer.set_input("a b");
    ast = parser.parse();
    spec.width = 1500;
    pages.set_page_spec(spec);
    result = typesetter.typeset(*ast);
    assert(result->children.size() == 1 && text(*result->children[0]) == "a b");
    spec.width = 500;
    pages.set_page_spec(spec);
    result = typesetter.typeset(*ast);
    assert(result->children.size() == 2);
    assert(text(*result->children[0]) == "a" && text(*result->children[1]) == "b");
}
