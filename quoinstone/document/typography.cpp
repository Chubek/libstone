#include "typography.hpp"
#include <SheenBidi/SheenBidi.h>
#include <hb-ot.h>
#include <utf8proc.h>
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
    if (text.size() > static_cast<std::size_t>(std::numeric_limits<SBInteger>::max()))
        throw std::length_error("bidi line is too long");
    // Validate UTF-8 before passing it to SheenBidi. Its UTF-8 run offsets
    // are already byte offsets, including for non-BMP characters.
    for (std::size_t offset = 0; offset < text.size();) {
        utf8proc_int32_t code;
        offset += decode(text, offset, code);
    }
    const SBCodepointSequence sequence{SBStringEncodingUTF8, text.data(), text.size()};
    std::unique_ptr<const _SBAlgorithm, decltype(&SBAlgorithmRelease)>
        algorithm(SBAlgorithmCreate(&sequence), SBAlgorithmRelease);
    if (!algorithm) throw std::runtime_error("Unicode bidi resolution failed");

    BidiLine line{{}, false};
    for (std::size_t offset = 0; offset < text.size();) {
        std::unique_ptr<const _SBParagraph, decltype(&SBParagraphRelease)> paragraph(
            SBAlgorithmCreateParagraph(algorithm.get(), offset, text.size() - offset, SBLevelDefaultLTR),
            SBParagraphRelease);
        if (!paragraph) throw std::runtime_error("Unicode bidi paragraph resolution failed");
        const auto length = SBParagraphGetLength(paragraph.get());
        if (!length || length > text.size() - offset)
            throw std::runtime_error("invalid Unicode bidi paragraph");
        if (!offset) line.rtl = (SBParagraphGetBaseLevel(paragraph.get()) & 1) != 0;
        std::unique_ptr<const _SBLine, decltype(&SBLineRelease)> visual(
            SBParagraphCreateLine(paragraph.get(), offset, length), SBLineRelease);
        if (!visual) throw std::runtime_error("Unicode bidi line resolution failed");
        const auto count = SBLineGetRunCount(visual.get());
        const auto* runs = SBLineGetRunsPtr(visual.get());
        if (count && !runs) throw std::runtime_error("invalid Unicode bidi runs");
        for (SBUInteger i = 0; i < count; ++i) {
            const auto& run = runs[i];
            if (run.offset < offset || run.offset > offset + length ||
                run.length > offset + length - run.offset)
                throw std::runtime_error("invalid Unicode bidi run");
            line.runs.push_back({run.offset, run.length, (run.level & 1) != 0});
        }
        offset += length;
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
