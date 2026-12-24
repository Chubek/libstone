#include "typography.hpp"
#include <fribidi.h>
#include <hb-ot.h>
#include <utf8proc.h>
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace quoinstone::document::typography {
namespace {
std::size_t decode(std::string_view text, std::size_t offset, utf8proc_int32_t& code) {
    const auto length = utf8proc_iterate(
        reinterpret_cast<const utf8proc_uint8_t*>(text.data() + offset), text.size() - offset, &code);
    if (length <= 0) throw std::runtime_error("invalid UTF-8 in layout");
    return static_cast<std::size_t>(length);
}
}

Font open_font(const char* path, int scale) {
    Font font(nullptr, hb_font_destroy);
    std::unique_ptr<hb_blob_t, decltype(&hb_blob_destroy)> blob(hb_blob_create_from_file_or_fail(path), hb_blob_destroy);
    if (!blob) return font;
    std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> face(hb_face_create(blob.get(), 0), hb_face_destroy);
    if (!hb_face_get_glyph_count(face.get())) return font;
    font.reset(hb_font_create(face.get()));
    if (font.get() == hb_font_get_empty()) return Font(nullptr, hb_font_destroy);
    hb_ot_font_set_funcs(font.get());
    if (scale > 0) hb_font_set_scale(font.get(), scale, scale);
    return font;
}

BidiLine bidi_line(std::string_view text) {
    if (text.empty()) return {{}, false};
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<FriBidiStrIndex>::max()))
        throw std::length_error("bidi line is too long");
    std::vector<FriBidiChar> codepoints;
    std::vector<std::size_t> offsets;
    for (std::size_t offset = 0; offset < text.size();) {
        offsets.push_back(offset);
        utf8proc_int32_t code;
        offset += decode(text, offset, code);
        codepoints.push_back(code);
    }
    offsets.push_back(text.size());
    const auto size = static_cast<FriBidiStrIndex>(codepoints.size());
    std::vector<FriBidiCharType> types(size);
    std::vector<FriBidiBracketType> brackets(size);
    std::vector<FriBidiLevel> levels(size);
    std::vector<FriBidiStrIndex> order(size);
    for (FriBidiStrIndex i = 0; i < size; ++i) order[i] = i;
    fribidi_get_bidi_types(codepoints.data(), size, types.data());
    fribidi_get_bracket_types(codepoints.data(), size, types.data(), brackets.data());
    FriBidiParType paragraph = FRIBIDI_PAR_ON;
    if (!fribidi_get_par_embedding_levels_ex(types.data(), brackets.data(), size, &paragraph, levels.data()) ||
        !fribidi_reorder_line(0, types.data(), size, 0, paragraph, levels.data(), nullptr, order.data()))
        throw std::runtime_error("Unicode bidi resolution failed");

    BidiLine line{{}, FRIBIDI_IS_RTL(paragraph) != 0};
    for (FriBidiStrIndex i = 0; i < size;) {
        const auto first = order[i];
        const auto level = levels[first];
        const bool rtl = (level & 1) != 0;
        auto last = first;
        ++i;
        while (i < size && order[i] == last + (rtl ? -1 : 1) && levels[order[i]] == level)
            last = order[i++];
        const auto begin = offsets[std::min(first, last)];
        const auto end = offsets[std::max(first, last) + 1];
        line.runs.push_back({begin, end - begin, rtl});
    }
    return line;
}

std::vector<std::size_t> grapheme_boundaries(std::string_view text) {
    if (text.empty()) return {0};
    std::vector<std::size_t> result{0};
    utf8proc_int32_t previous, state = 0;
    for (auto offset = decode(text, 0, previous); offset < text.size();) {
        utf8proc_int32_t code;
        const auto length = decode(text, offset, code);
        if (utf8proc_grapheme_break_stateful(previous, code, &state)) result.push_back(offset);
        previous = code;
        offset += length;
    }
    result.push_back(text.size());
    return result;
}

}
