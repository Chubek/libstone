#pragma once

#include <cstddef>
#include <string_view>

namespace quoinstone::document {

// Width of a Unicode scalar, or zero for an ill-formed UTF-8 sequence.
inline std::size_t utf8_width(std::string_view text, std::size_t start) {
    const auto c = static_cast<unsigned char>(text[start]);
    const std::size_t width = c < 0x80 ? 1 : c >= 0xC2 && c <= 0xDF ? 2 :
        c >= 0xE0 && c <= 0xEF ? 3 : c >= 0xF0 && c <= 0xF4 ? 4 : 0;
    if (width > text.size() - start) return 0;
    for (std::size_t i = 1; i < width; ++i) {
        const auto byte = static_cast<unsigned char>(text[start + i]);
        if ((byte & 0xC0) != 0x80 ||
            (i == 1 && ((c == 0xE0 && byte < 0xA0) || (c == 0xED && byte >= 0xA0) ||
                        (c == 0xF0 && byte < 0x90) || (c == 0xF4 && byte >= 0x90)))) return 0;
    }
    return width;
}

}
