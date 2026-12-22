#ifndef DOMTEX_FONTS_FONT_LOADER_H
#define DOMTEX_FONTS_FONT_LOADER_H

#include <string>
#include <memory>
#include <vector>

namespace domtex {

struct FontMetrics;
struct FontSpec;

class FontLoader {
public:
    FontLoader();
    ~FontLoader();

    // Load a TrueType/OpenType font via FreeType
    bool load_truetype(const std::string& path, FontMetrics& metrics);

    // Load a Type1 font
    bool load_type1(const std::string& path, FontMetrics& metrics);

    // Load a TeX font metric (.tfm) file
    bool load_tfm(const std::string& path, FontMetrics& metrics);

    // Load a virtual font (.vf) file
    bool load_vf(const std::string& path, FontMetrics& metrics);

    // Search for font files using kpathsea
    std::string find_font(const std::string& name, const std::string& extension = ".ttf");

    // List system font directories
    std::vector<std::string> font_dirs() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif
