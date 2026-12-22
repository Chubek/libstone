#ifdef NDEBUG
#undef NDEBUG
#endif
#include "font_loader.h"
#include "font_manager.h"
#include <cassert>
#include <string>

int main() {
    const std::string root = QUOIN_TEST_ROOT;
    quotex::FontManager fonts;
    assert(fonts.load_font("roboto", root + "/third_party/imgui/misc/fonts/Roboto-Medium.ttf"));
    auto wide = fonts.glyph_width("roboto", 'W');
    auto narrow = fonts.glyph_width("roboto", 'i');
    assert(wide && narrow && *wide > *narrow && *narrow > 0);
    assert(fonts.glyph_width("roboto", 0x00e9));
    assert(!fonts.load_font("bad", root + "/quoinstone/fonts/font_loader.cpp"));
    assert(!fonts.glyph_width("bad", 'A'));
    quotex::FontLoader loader;
    quotex::FontMetrics metrics;
    assert(loader.load_truetype(root + "/third_party/fonttools/Tests/ttx/data/TestWOFF.woff", metrics));
    assert(!metrics.unicode_widths.empty());
    assert(!loader.load_tfm(root + "/third_party/imgui/misc/fonts/Roboto-Medium.ttf", metrics));
}
