#include "postscript_output.h"
#include "tokenizer.h"
#include "expander.h"
#include "parser.h"
#include "typesetter.h"
#include "page_builder.h"
#include "../fonts/font_manager.h"
#include <postscript/output.hpp>
#include <postscript/pdf.hpp>
#include <postscript/session.hpp>
#ifdef QUOTEX_TEST_ENGINE
#include "../include/domtex/domtex.h"
#endif
#include <cassert>
#include <memory>
#include <vector>

int main() {
    using namespace quotex;
    Tokenizer tokenizer;
    Expander expander;
    Parser parser(tokenizer, expander);
    FontManager fonts;
    PageBuilder pages;
    Typesetter typesetter(fonts, pages);
    auto render = [&](const std::string& text) {
        tokenizer.set_input(text);
        auto ast = parser.parse();
        std::vector<std::unique_ptr<TypesetNode>> nodes;
        nodes.push_back(typesetter.typeset(*ast));
        pages.build_pages(nodes);
        return render_postscript(pages);
    };

    auto result = render("Hi");
    assert(result && result.pages == 1);
    assert(result.source.find("rectfill") != std::string::npos);
    assert(result.source.find("showpage\n") != std::string::npos);
    quoinstone::postscript::PageCollector collected(4);
    quoinstone::postscript::SessionOptions options;
    options.output = &collected;
    options.execution_step_limit = 65536;
    options.instruction_limit = 100000000;
    quoinstone::postscript::Session session(options);
    assert(session.evaluate(result.source).error.empty());
    assert(collected.pages().size() == 1 && !collected.pages()[0].marks.empty());
    assert(quoinstone::postscript::encode_pdf(collected.pages()).find("%PDF-") == 0);
    auto non_ascii = render("caf\xc3\xa9");
    assert(!non_ascii && non_ascii.source.empty());
    auto command = render("\\command");
    assert(!command && command.source.empty());

    PageSpec spec;
    spec.width = spec.height = 100 * 65536;
    spec.left_margin = spec.right_margin = spec.top_margin = spec.bottom_margin = 10 * 65536;
    pages.set_page_spec(spec);
    auto multiple = render(std::string(100, ' '));
    assert(multiple && multiple.pages > 1);
    auto too_long = render(std::string(129, ' '));
    assert(!too_long && too_long.source.empty());
#ifdef QUOTEX_TEST_ENGINE
    Engine engine;
    auto compiled = compile_postscript(engine, "Hi");
    assert(compiled && compiled.pages == 1);
#endif
}
