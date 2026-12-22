#include "unicode_text.hpp"

#include <mulib-bidi.h>
#include <mulib-unibreak.h>

#include <cstdlib>
#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>

namespace quoinstone::international {
namespace {
int native_base(BaseDirection base) {
    switch (base) {
    case BaseDirection::left_to_right: return 0;
    case BaseDirection::right_to_left: return 1;
    case BaseDirection::automatic_ltr: return -1;
    case BaseDirection::automatic_rtl: return -2;
    }
    throw std::invalid_argument("invalid base direction");
}

using Context = std::unique_ptr<mulib_uniproc_t, decltype(&mulib_uniproc_close)>;
using Paragraph = std::unique_ptr<mulib_bidi_paragraph_t, decltype(&mulib_bidi_paragraph_close)>;
using Boundaries = std::unique_ptr<mulib_unibreak_boundary_t, decltype(&std::free)>;

struct Result {
    mulib_bidi_result_t value{};
    ~Result() { mulib_bidi_destroy(&value); }
};
}

struct UnicodeText::Impl {
    std::string text;
    Context context{nullptr, mulib_uniproc_close};
    Paragraph paragraph{nullptr, mulib_bidi_paragraph_close};
    using LocaleKey = std::pair<bool, std::string>;
    mutable std::map<LocaleKey, std::vector<Boundary>> line_cache;
    mutable std::map<LocaleKey, std::vector<std::size_t>> grapheme_cache;

    Impl(std::string input, BaseDirection base) : text(std::move(input)) {
        int direction = native_base(base);
        context.reset(mulib_uniproc_open(nullptr, 0));
        if (!context) throw std::runtime_error("Unicode backend unavailable");
        paragraph.reset(mulib_bidi_paragraph_open(context.get(), text.data(), text.size(), direction));
        if (!paragraph) throw std::runtime_error("invalid UTF-8 or Unicode paragraph resolution failed");
    }

    Boundaries boundaries(mulib_unibreak_kind_t kind, const char* locale,
                          std::size_t& count) const {
        mulib_unibreak_boundary_t* raw = nullptr;
        if (mulib_unibreak_find(context.get(), kind, locale, text.data(), text.size(), &raw, &count))
            throw std::runtime_error("Unicode boundary detection failed");
        return Boundaries(raw, std::free);
    }
};

UnicodeText::UnicodeText(std::string text, BaseDirection base)
    : impl_(std::make_unique<Impl>(std::move(text), base)) {}
UnicodeText::~UnicodeText() = default;

std::string_view UnicodeText::text() const noexcept { return impl_->text; }

std::vector<Boundary> UnicodeText::line_breaks(const char* locale) const {
    Impl::LocaleKey key{locale != nullptr, locale ? locale : ""};
    auto found = impl_->line_cache.find(key);
    if (found != impl_->line_cache.end()) return found->second;
    std::size_t count = 0;
    auto boundaries = impl_->boundaries(MULIB_UNIBREAK_LINE, locale, count);
    std::vector<Boundary> result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        result.push_back({boundaries.get()[i].offset, boundaries.get()[i].status >= 100});
    impl_->line_cache.emplace(std::move(key), result);
    return result;
}

std::vector<std::size_t> UnicodeText::grapheme_breaks(const char* locale) const {
    Impl::LocaleKey key{locale != nullptr, locale ? locale : ""};
    auto found = impl_->grapheme_cache.find(key);
    if (found != impl_->grapheme_cache.end()) return found->second;
    std::size_t count = 0;
    auto boundaries = impl_->boundaries(MULIB_UNIBREAK_GRAPHEME, locale, count);
    std::vector<std::size_t> result;
    result.reserve(count);
    for (std::size_t i = 0; i < count; ++i) result.push_back(boundaries.get()[i].offset);
    impl_->grapheme_cache.emplace(std::move(key), result);
    return result;
}

VisualLine UnicodeText::visual_line(std::size_t start, std::size_t length) const {
    Result native;
    if (mulib_bidi_paragraph_line(impl_->paragraph.get(), start, length, &native.value))
        throw std::runtime_error("invalid line range or bidi line resolution failed");
    VisualLine line{native.value.paragraph_level, {}};
    line.runs.reserve(native.value.count);
    for (std::size_t i = 0; i < native.value.count; ++i) {
        const auto& run = native.value.runs[i];
        line.runs.push_back({run.start, run.length, run.level});
    }
    return line;
}

VisualParts UnicodeText::visual_parts(std::size_t start, std::size_t length,
                                      const std::vector<LogicalSpan>& spans,
                                      const char* locale) const {
    if (start > impl_->text.size() || length > impl_->text.size() - start)
        throw std::runtime_error("invalid line range");
    const auto end = start + length;
    auto graphemes = grapheme_breaks(locale);
    auto is_grapheme = [&](std::size_t at) {
        return std::binary_search(graphemes.begin(), graphemes.end(), at);
    };
    if (!is_grapheme(start) || !is_grapheme(end))
        throw std::runtime_error("line splits a grapheme");
    for (const auto& boundary : line_breaks(locale))
        if (boundary.mandatory && boundary.offset > start && boundary.offset < end)
            throw std::runtime_error("line crosses a mandatory break");
    auto at = start;
    for (const auto& span : spans) {
        if (span.start != at || span.length == 0 || span.length > end - at)
            throw std::runtime_error("style spans do not partition line");
        at += span.length;
        if (!is_grapheme(at)) throw std::runtime_error("style span splits a grapheme");
    }
    if (at != end) throw std::runtime_error("style spans do not partition line");
    auto line = visual_line(start, length);
    VisualParts result{line.paragraph_level, {}};
    for (const auto& run : line.runs) {
        std::vector<VisualPart> parts;
        const auto run_end = run.start + run.length;
        for (const auto& span : spans) {
            const auto part_start = std::max(run.start, span.start);
            const auto part_end = std::min(run_end, span.start + span.length);
            if (part_start < part_end) {
                if (!is_grapheme(part_start) || !is_grapheme(part_end))
                    throw std::runtime_error("bidi run splits a grapheme");
                parts.push_back({part_start, part_end - part_start, span.index, run.level});
            }
        }
        if (run.level % 2) std::reverse(parts.begin(), parts.end());
        result.parts.insert(result.parts.end(), parts.begin(), parts.end());
    }
    return result;
}
} // namespace quoinstone::international
