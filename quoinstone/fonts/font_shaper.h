#ifndef QUOTEX_FONTS_FONT_SHAPER_H
#define QUOTEX_FONTS_FONT_SHAPER_H

#include <string>
#include <vector>
#include <memory>
#include <cstdint>
#include <optional>

namespace quotex {

struct GlyphInfo {
    uint32_t codepoint;
    int32_t x_offset;
    int32_t y_offset;
    int32_t x_advance;
    int32_t y_advance;
    uint32_t cluster;
};

struct ShapedText {
    std::string font_family;
    int32_t font_size;
    std::vector<GlyphInfo> glyphs;
    std::string language;
    bool is_rtl = false;
};

class FontShaper {
public:
    FontShaper();
    ~FontShaper();

    // Shape text using HarfBuzz
    ShapedText shape(const std::string& text,
                     const std::string& font_family,
                     int32_t font_size,
                     const std::string& language = "en");

    // Legacy language-based direction approximation.
    ShapedText shape_bidi(const std::string& text,
                          const std::string& font_family,
                          int32_t font_size,
                          const std::string& language = "en");

    // Enable/disable specific OpenType features
    void enable_feature(const std::string& tag);
    void disable_feature(const std::string& tag);

    // Set script
    void set_script(const std::string& script);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
