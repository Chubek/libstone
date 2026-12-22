#include <quoinstone/document.hpp>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace quoinstone::document;

static void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

static Document paragraph(const std::string& text) {
    Document d;
    d.root = DocumentNode("document", "", {DocumentNode("paragraph", "", {DocumentNode("text", text)})});
    return d;
}

static double advance(const DisplayLine& line) {
    double width = 0;
    for (const auto& run : line.runs)
        for (const auto& glyph : run.glyphs) width += glyph.advance;
    return width;
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "pass a path to a regular TrueType font");
        Options o;
        o.font = argv[1];
        o.use_document_geometry = false;
        o.margin = 0;
        o.page_width = 200;
        o.page_height = 200;
        o.justify = false;
        const auto d = paragraph("alpha beta");
        const double full = advance(layout(d, o).pages.at(0).lines.at(0));
        check(full > 30, "test requires a line wider than minimum page width");

        for (bool verify : {false, true}) {
            o.verify_smt = verify;
            o.page_width = full;
            auto exact = layout(d, o);
            check(exact.pages.at(0).lines.size() == 1, "exact fit should remain on one line");

            o.page_width = full - 0.005;
            auto wrapped = layout(d, o);
            const auto& lines = wrapped.pages.at(0).lines;
            check(lines.size() == 2, "slightly oversized line must wrap");
            check(lines[0].logical_text == "alpha" && lines[1].logical_text == "beta",
                  "wrap must preserve words");
            for (const auto& line : lines)
                check(advance(line) <= o.page_width, "line exceeds text area");

            o.page_width = 200;
            auto word = paragraph("extraordinarilylongword");
            const double word_width = advance(layout(word, o).pages.at(0).lines.at(0));
            o.page_width = word_width - 0.005;
            bool rejected = false;
            try { (void)layout(word, o); }
            catch (const std::runtime_error&) { rejected = true; }
            check(rejected, "oversized unbreakable word must fail");
        }
        std::cout << "layout width tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
