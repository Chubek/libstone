#include "font_loader.h"
#include "font_manager.h"
#include <filesystem>

namespace domtex {

struct FontLoader::Impl {};

FontLoader::FontLoader() : impl_(std::make_unique<Impl>()) {}
FontLoader::~FontLoader() = default;

bool FontLoader::load_truetype(const std::string& path, FontMetrics& metrics) {
    if (path.empty() || !std::filesystem::is_regular_file(path)) return false;
    metrics.char_widths.assign(256, 500);
    metrics.char_heights.assign(256, 700);
    metrics.char_depths.assign(256, 0);
    return true;
}

bool FontLoader::load_type1(const std::string& path, FontMetrics& metrics) {
    return load_truetype(path, metrics);
}

bool FontLoader::load_tfm(const std::string& path, FontMetrics& metrics) {
    return load_truetype(path, metrics);
}

bool FontLoader::load_vf(const std::string& path, FontMetrics& metrics) {
    return load_truetype(path, metrics);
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

} // namespace domtex
