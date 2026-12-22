#ifndef QUOTEX_FONTS_FONT_MANAGER_H
#define QUOTEX_FONTS_FONT_MANAGER_H

#include <string>
#include <vector>
#include <memory>
#include <unordered_map>
#include <cstdint>
#include <optional>

namespace quotex {

struct FontMetrics {
    int32_t design_size = 0;
    int32_t em = 0;
    int32_t ex = 0;
    int32_t x_height = 0;
    int32_t quad = 0;
    int32_t slant = 0;
    std::vector<int32_t> char_widths;
    std::vector<int32_t> char_heights;
    std::vector<int32_t> char_depths;
    std::vector<int32_t> italic_corrections;
    std::vector<std::pair<int32_t, int32_t>> ligatures;
    std::vector<int32_t> kerns;
    std::unordered_map<uint32_t, int32_t> unicode_widths;
};

struct FontSpec {
    std::string family;
    std::string style;    // regular, bold, italic, bolditalic
    std::string variant;  // normal, smallcaps
    int32_t size;         // in scaled points
    bool is_opentype = false;
};

class FontManager {
public:
    FontManager();
    ~FontManager();

    // Load a font
    bool load_font(const std::string& family, const std::string& path);

    // Get metrics for a loaded font
    const FontMetrics* get_metrics(const std::string& family) const;

    // Get glyph width
    std::optional<int32_t> glyph_width(const std::string& family, uint32_t codepoint) const;

    // Get kerning between two glyphs
    std::optional<int32_t> get_kern(const std::string& family, uint32_t left, uint32_t right) const;

    // Get ligature for a pair of glyphs
    std::optional<uint32_t> get_ligature(const std::string& family, uint32_t left, uint32_t right) const;

    // Font scaling
    void set_scale(const std::string& family, double scale);

    // List available fonts
    std::vector<std::string> available_fonts() const;

    // OpenType feature support
    void enable_feature(const std::string& family, const std::string& feature);
    void disable_feature(const std::string& family, const std::string& feature);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif
