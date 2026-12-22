#include "font_shaper.h"
#include <algorithm>

namespace domtex {

struct FontShaper::Impl {
    std::vector<std::string> enabled_features;
    std::string script = "latn";
};

FontShaper::FontShaper() : impl_(std::make_unique<Impl>()) {}
FontShaper::~FontShaper() = default;

ShapedText FontShaper::shape(const std::string& text,
                             const std::string& font_family,
                             int32_t font_size,
                             const std::string& language) {
    ShapedText result;
    result.font_family = font_family;
    result.font_size = font_size;
    result.language = language;
    for (size_t i = 0; i < text.size(); ++i) {
        result.glyphs.push_back(GlyphInfo{
            static_cast<uint32_t>(static_cast<unsigned char>(text[i])), 0, 0,
            font_size / 2, 0, static_cast<uint32_t>(i)
        });
    }
    return result;
}

ShapedText FontShaper::shape_bidi(const std::string& text,
                                  const std::string& font_family,
                                  int32_t font_size,
                                  const std::string& language) {
    ShapedText result = shape(text, font_family, font_size, language);
    if (language == "ar" || language == "he") {
        std::reverse(result.glyphs.begin(), result.glyphs.end());
        result.is_rtl = true;
    }
    return result;
}

void FontShaper::enable_feature(const std::string& tag) {
    impl_->enabled_features.push_back(tag);
}

void FontShaper::disable_feature(const std::string& tag) {
    impl_->enabled_features.erase(
        std::remove(impl_->enabled_features.begin(), impl_->enabled_features.end(), tag),
        impl_->enabled_features.end());
}

void FontShaper::set_script(const std::string& script) {
    impl_->script = script;
}

} // namespace domtex
