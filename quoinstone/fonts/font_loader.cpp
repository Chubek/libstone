#include "font_loader.h"
#include "font_manager.h"
#include <filesystem>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_FONT_FORMATS_H
#include <cstring>

namespace quotex {

struct FontLoader::Impl {};

FontLoader::FontLoader() : impl_(std::make_unique<Impl>()) {}
FontLoader::~FontLoader() = default;

bool FontLoader::load_truetype(const std::string& path, FontMetrics& metrics) {
    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library)) return false;
    FT_Face face = nullptr;
    if (FT_New_Face(library, path.c_str(), 0, &face)) {
        FT_Done_FreeType(library);
        return false;
    }
    const char* format = FT_Get_Font_Format(face);
    if (!format || (std::strcmp(format, "TrueType") && std::strcmp(format, "CFF")) ||
        !face->units_per_EM || FT_Select_Charmap(face, FT_ENCODING_UNICODE)) {
        FT_Done_Face(face);
        FT_Done_FreeType(library);
        return false;
    }
    FontMetrics loaded{};
    loaded.design_size = loaded.em = loaded.quad = 1000;
    loaded.char_widths.assign(256, 0);
    loaded.char_heights.assign(256, 0);
    loaded.char_depths.assign(256, 0);
    loaded.italic_corrections.assign(256, 0);
    FT_UInt glyph = 0;
    FT_ULong cp = FT_Get_First_Char(face, &glyph);
    while (glyph) {
        if (cp <= 0x10ffff && !FT_Load_Glyph(face, glyph, FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING)) {
            const auto& m = face->glyph->metrics;
            auto scale = [&](FT_Pos value) {
                return static_cast<int32_t>(static_cast<int64_t>(value) * 1000 / face->units_per_EM);
            };
            const auto width = scale(m.horiAdvance);
            loaded.unicode_widths[static_cast<uint32_t>(cp)] = width;
            if (cp < 256) {
                loaded.char_widths[cp] = width;
                loaded.char_heights[cp] = scale(m.horiBearingY);
                loaded.char_depths[cp] = scale(m.height - m.horiBearingY);
            }
        }
        cp = FT_Get_Next_Char(face, cp, &glyph);
    }
    if (loaded.char_heights.size() > 'x') loaded.ex = loaded.x_height = loaded.char_heights['x'];
    FT_Done_Face(face);
    FT_Done_FreeType(library);
    metrics = std::move(loaded);
    return true;
}

bool FontLoader::load_type1(const std::string& path, FontMetrics& metrics) {
    (void)path; (void)metrics;
    return false;
}

bool FontLoader::load_tfm(const std::string& path, FontMetrics& metrics) {
    (void)path; (void)metrics;
    return false;
}

bool FontLoader::load_vf(const std::string& path, FontMetrics& metrics) {
    (void)path; (void)metrics;
    return false;
}

std::string FontLoader::find_font(const std::string& name, const std::string& extension) {
    for (const auto& dir : font_dirs()) {
        std::filesystem::path candidate = std::filesystem::path(dir) / (name + extension);
        if (std::filesystem::exists(candidate)) return candidate.string();
    }
    return name + extension;
}

std::vector<std::string> FontLoader::font_dirs() const {
    return {"/usr/share/fonts", "/usr/local/share/fonts"};
}

} // namespace quotex
