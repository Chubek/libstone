#include "color.h"
#include <algorithm>

namespace quotex {

struct ColorManager::Impl {
    std::unordered_map<std::string, ColorValue> named_colors;
    ColorValue text_color = GrayColor{0.0};
    ColorValue bg_color = GrayColor{1.0};
};

ColorManager::ColorManager() : impl_(std::make_unique<Impl>()) {}
ColorManager::~ColorManager() = default;

void ColorManager::define_color(const std::string& name, const ColorValue& color) {
    impl_->named_colors[name] = color;
}

std::optional<ColorValue> ColorManager::get_color(const std::string& name) const {
    auto it = impl_->named_colors.find(name);
    if (it != impl_->named_colors.end()) return it->second;
    return std::nullopt;
}

RGBColor ColorManager::cmyk_to_rgb(const CMYKColor& cmyk) {
    double r = 1.0 - std::min(1.0, cmyk.c + cmyk.k);
    double g = 1.0 - std::min(1.0, cmyk.m + cmyk.k);
    double b = 1.0 - std::min(1.0, cmyk.y + cmyk.k);
    return {static_cast<uint8_t>(r * 255), static_cast<uint8_t>(g * 255),
            static_cast<uint8_t>(b * 255)};
}

CMYKColor ColorManager::rgb_to_cmyk(const RGBColor& rgb) {
    double r = rgb.r / 255.0, g = rgb.g / 255.0, b = rgb.b / 255.0;
    double k = 1.0 - std::max({r, g, b});
    if (k >= 1.0) return {0, 0, 0, 1.0};
    double c = (1.0 - r - k) / (1.0 - k);
    double m = (1.0 - g - k) / (1.0 - k);
    double y = (1.0 - b - k) / (1.0 - k);
    return {c, m, y, k};
}

void ColorManager::set_text_color(const ColorValue& color) { impl_->text_color = color; }
void ColorManager::set_bg_color(const ColorValue& color) { impl_->bg_color = color; }
ColorValue ColorManager::current_text_color() const { return impl_->text_color; }
ColorValue ColorManager::current_bg_color() const { return impl_->bg_color; }

} // namespace quotex
