#include "font_manager.h"
#include "font_loader.h"
#include <algorithm>
#include <filesystem>
#include <ft2build.h>
#include FT_FREETYPE_H

namespace quotex {

struct FontManager::Impl {
    std::unordered_map<std::string, FontMetrics> metrics;
    std::unordered_map<std::string, double> scales;
    std::unordered_map<std::string, std::vector<std::string>> features;
    std::unordered_map<std::string, std::string> paths;
};

FontManager::FontManager() : impl_(std::make_unique<Impl>()) {}
FontManager::~FontManager() = default;

bool FontManager::load_font(const std::string& family, const std::string& path) {
    if (family.empty()) return false;
    if (!path.empty() && !std::filesystem::is_regular_file(path)) return false;
    FontMetrics fm{};
    if (!path.empty()) {
        FontLoader loader;
        if (!loader.load_truetype(path, fm)) return false;
    } else {
        fm.char_widths.assign(256, 500);
        fm.char_heights.assign(256, 700);
        fm.char_depths.assign(256, 0);
        fm.italic_corrections.assign(256, 0);
    }
    impl_->metrics[family] = fm;
    impl_->scales[family] = 1.0;
    impl_->paths[family] = path;
    return true;
}

const FontMetrics* FontManager::get_metrics(const std::string& family) const {
    auto it = impl_->metrics.find(family);
    return it != impl_->metrics.end() ? &it->second : nullptr;
}

std::optional<int32_t> FontManager::glyph_width(const std::string& family, uint32_t codepoint) const {
    auto* m = get_metrics(family);
    if (!m) return std::nullopt;
    auto glyph = m->unicode_widths.find(codepoint);
    if (!m->unicode_widths.empty() && glyph == m->unicode_widths.end()) return std::nullopt;
    int32_t width = glyph != m->unicode_widths.end() ? glyph->second :
        (codepoint < m->char_widths.size() ? m->char_widths[codepoint] : 500);
    auto scale_it = impl_->scales.find(family);
    double scale = scale_it == impl_->scales.end() ? 1.0 : scale_it->second;
    return static_cast<int32_t>(width * scale);
}

std::optional<int32_t> FontManager::get_kern(const std::string& family, uint32_t left, uint32_t right) const {
    auto path = impl_->paths.find(family);
    if (path == impl_->paths.end() || path->second.empty()) return std::nullopt;
    FT_Library library = nullptr;
    if (FT_Init_FreeType(&library)) return std::nullopt;
    FT_Face face = nullptr;
    if (FT_New_Face(library, path->second.c_str(), 0, &face)) {
        FT_Done_FreeType(library);
        return std::nullopt;
    }
    FT_Vector kern{};
    const auto l = FT_Get_Char_Index(face, left);
    const auto r = FT_Get_Char_Index(face, right);
    const bool ok = l && r && face->units_per_EM &&
        !FT_Get_Kerning(face, l, r, FT_KERNING_UNSCALED, &kern);
    int32_t value = ok ? static_cast<int32_t>(
        static_cast<int64_t>(kern.x) * 1000 / face->units_per_EM) : 0;
    FT_Done_Face(face);
    FT_Done_FreeType(library);
    if (!ok) return std::nullopt;
    auto scale = impl_->scales.find(family);
    return static_cast<int32_t>(value * (scale == impl_->scales.end() ? 1.0 : scale->second));
}

std::optional<uint32_t> FontManager::get_ligature(const std::string& family, uint32_t left, uint32_t right) const {
    (void)family; (void)left; (void)right;
    return std::nullopt;
}

void FontManager::set_scale(const std::string& family, double scale) {
    impl_->scales[family] = scale;
}

std::vector<std::string> FontManager::available_fonts() const {
    std::vector<std::string> fonts;
    for (const auto& [name, _] : impl_->metrics) fonts.push_back(name);
    return fonts;
}

void FontManager::enable_feature(const std::string& family, const std::string& feature) {
    impl_->features[family].push_back(feature);
}
void FontManager::disable_feature(const std::string& family, const std::string& feature) {
    auto& features = impl_->features[family];
    features.erase(std::remove(features.begin(), features.end(), feature), features.end());
}

} // namespace quotex
