#include "font_manager.h"
#include <algorithm>
#include <filesystem>

namespace domtex {

struct FontManager::Impl {
    std::unordered_map<std::string, FontMetrics> metrics;
    std::unordered_map<std::string, double> scales;
    std::unordered_map<std::string, std::vector<std::string>> features;
};

FontManager::FontManager() : impl_(std::make_unique<Impl>()) {}
FontManager::~FontManager() = default;

bool FontManager::load_font(const std::string& family, const std::string& path) {
    if (family.empty()) return false;
    if (!path.empty() && !std::filesystem::is_regular_file(path)) return false;
    FontMetrics fm{};
    fm.char_widths.assign(256, 500);
    fm.char_heights.assign(256, 700);
    fm.char_depths.assign(256, 0);
    fm.italic_corrections.assign(256, 0);
    impl_->metrics[family] = fm;
    impl_->scales[family] = 1.0;
    return true;
}

const FontMetrics* FontManager::get_metrics(const std::string& family) const {
    auto it = impl_->metrics.find(family);
    return it != impl_->metrics.end() ? &it->second : nullptr;
}

std::optional<int32_t> FontManager::glyph_width(const std::string& family, uint32_t codepoint) const {
    auto* m = get_metrics(family);
    if (!m) return std::nullopt;
    int32_t width = codepoint < m->char_widths.size() ? m->char_widths[codepoint] : 500;
    auto scale_it = impl_->scales.find(family);
    double scale = scale_it == impl_->scales.end() ? 1.0 : scale_it->second;
    return static_cast<int32_t>(width * scale);
}

std::optional<int32_t> FontManager::get_kern(const std::string& family, uint32_t left, uint32_t right) const {
    (void)family;
    if ((left == 'A' && right == 'V') || (left == 'T' && right == 'o') ||
        (left == 'W' && right == 'a')) {
        return -50;
    }
    return std::nullopt;
}

std::optional<uint32_t> FontManager::get_ligature(const std::string& family, uint32_t left, uint32_t right) const {
    (void)family;
    if (left == 'f' && right == 'i') return 0xFB01;
    if (left == 'f' && right == 'l') return 0xFB02;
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

} // namespace domtex
