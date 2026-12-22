#include <quoinstone/document.hpp>
#include <mulib-fontshape.h>
#include <iostream>
#include <stdexcept>

using namespace quoinstone::document;

static void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

int main(int argc, char** argv) {
    try {
        check(argc == 2, "pass a Latin-only TrueType font path");
        Options options;
        options.font = argv[1];
        options.justify = false;
        Document doc;
        const std::string persian = "فارسی";
        const std::string text = "Latin " + persian + " test";
        doc.root = DocumentNode("document", "", {DocumentNode("paragraph", "", {DocumentNode("text", text)})});
        auto display = layout(doc, options);
        const auto& line = display.pages.at(0).lines.at(0);
        check(line.logical_text == text, "logical text changed");
        const GlyphRun* arabic = nullptr;
        bool primary = false;
        for (const auto& run : line.runs) {
            if (run.font_path == options.font) primary = true;
            std::string logical;
            for (const auto& glyph : run.glyphs) {
                check(glyph.id != 0, "missing glyph");
                logical += glyph.logical;
            }
            if (run.font_path != options.font && !logical.empty()) arabic = &run;
        }
        check(primary && arabic, "expected primary and fallback runs");
        auto font = mulib_fontshape_open(arabic->font_path.c_str(), 0, 1000, nullptr);
        check(font != nullptr, "fallback font could not be opened");
        mulib_fontshape_options_t shaping{};
        shaping.direction = "rtl";
        shaping.script = "Arab";
        shaping.language = doc.language.c_str();
        mulib_fontshape_run_t expected{};
        int status = mulib_fontshape_shape(font, persian.data(), persian.size(), &shaping, &expected);
        mulib_fontshape_close(font);
        check(status == 0, "reference shaping failed");
        check(expected.count == arabic->glyphs.size(), "fallback split contextual Arabic shaping");
        for (size_t i = 0; i < expected.count; ++i)
            check(expected.glyphs[i].glyph == arabic->glyphs[i].id, "Arabic glyphs differ from contextual shaping");
        mulib_fontshape_run_destroy(&expected);
        std::cout << "layout fallback tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
