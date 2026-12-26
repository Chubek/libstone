#pragma once

#include <hb.h>
#include <memory>
#include <string_view>
#include <string>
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
// Resolves paragraph embedding levels once, then applies line-specific
// reordering to arbitrary wrapped lines. Offsets are document byte offsets.
class BidiParagraph {
    struct Impl;
    std::unique_ptr<Impl> impl_;
public:
    explicit BidiParagraph(std::string_view text, std::size_t base=0);
    ~BidiParagraph();
    BidiParagraph(const BidiParagraph&)=delete;
    BidiParagraph& operator=(const BidiParagraph&)=delete;
    BidiLine line(std::size_t start, std::size_t length) const;
};
struct BreakOpportunity { std::size_t offset; bool hyphen; bool mandatory=false; };
std::vector<BreakOpportunity> break_opportunities(std::string_view text,std::string_view language);
std::vector<std::string> preferred_font_names(std::string_view language, hb_script_t script);
std::vector<std::size_t> grapheme_boundaries(std::string_view text);

}
