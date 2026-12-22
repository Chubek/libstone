#ifndef DOMTEX_CORE_COLOR_H
#define DOMTEX_CORE_COLOR_H

#include <string>
#include <unordered_map>
#include <cstdint>
#include <variant>
#include <memory>
#include <optional>

namespace domtex {

// Color models
struct RGBColor { uint8_t r, g, b; };
struct CMYKColor { double c, m, y, k; };
struct GrayColor { double gray; };
struct SpotColor { std::string name; double tint; };

using ColorValue = std::variant<RGBColor, CMYKColor, GrayColor, SpotColor>;

class ColorManager {
public:
    ColorManager();
    ~ColorManager();

    // Define a named color
    void define_color(const std::string& name, const ColorValue& color);

    // Look up a named color
    std::optional<ColorValue> get_color(const std::string& name) const;

    // Convert between color spaces
    static RGBColor cmyk_to_rgb(const CMYKColor& cmyk);
    static CMYKColor rgb_to_cmyk(const RGBColor& rgb);

    // Set current color for text and background
    void set_text_color(const ColorValue& color);
    void set_bg_color(const ColorValue& color);

    ColorValue current_text_color() const;
    ColorValue current_bg_color() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
