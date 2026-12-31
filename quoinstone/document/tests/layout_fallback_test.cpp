#include <quoinstone/document.hpp>
#include <hb.h>
#include <hb-ot.h>
#include <memory>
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
        std::unique_ptr<hb_blob_t,decltype(&hb_blob_destroy)> blob(hb_blob_create_from_file(arabic->font_path.c_str()),hb_blob_destroy);
        check(hb_blob_get_length(blob.get())>0,"fallback font could not be opened");
        std::unique_ptr<hb_face_t,decltype(&hb_face_destroy)> face(hb_face_create(blob.get(),0),hb_face_destroy);
        std::unique_ptr<hb_font_t,decltype(&hb_font_destroy)> font(hb_font_create(face.get()),hb_font_destroy);
        hb_ot_font_set_funcs(font.get());
        std::unique_ptr<hb_buffer_t,decltype(&hb_buffer_destroy)> buffer(hb_buffer_create(),hb_buffer_destroy);
        hb_buffer_set_direction(buffer.get(),HB_DIRECTION_RTL);
        hb_buffer_set_script(buffer.get(),HB_SCRIPT_ARABIC);
        hb_buffer_set_language(buffer.get(),hb_language_from_string(doc.language.c_str(),-1));
        hb_buffer_add_utf8(buffer.get(),persian.c_str(),static_cast<int>(persian.size()),0,-1);
        hb_shape(font.get(),buffer.get(),nullptr,0);
        unsigned count=0;const auto* expected=hb_buffer_get_glyph_infos(buffer.get(),&count);
        check(count==arabic->glyphs.size(),"fallback split contextual Arabic shaping");
        for(size_t i=0;i<count;++i)
            check(expected[i].codepoint==arabic->glyphs[i].id,"Arabic glyphs differ from contextual shaping");
        std::cout << "layout fallback tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
