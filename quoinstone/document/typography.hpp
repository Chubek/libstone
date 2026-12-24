#pragma once

#include <hb.h>
#include <memory>
#include <string_view>
#include <vector>

namespace quoinstone::document::typography {

using Font = std::unique_ptr<hb_font_t, decltype(&hb_font_destroy)>;
Font open_font(const char* path, int scale);

struct BidiRun {
    std::size_t start, length;
    bool rtl;
};
struct BidiLine {
    std::vector<BidiRun> runs;
    bool rtl;
};
BidiLine bidi_line(std::string_view text);
std::vector<std::size_t> grapheme_boundaries(std::string_view text);

}
