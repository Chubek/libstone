#include "unicode_text.hpp"

#include <algorithm>
#include <cassert>
#include <stdexcept>
#include <string>
#include <vector>

using namespace quoinstone::international;

template<class F> void must_fail(F f) {
    bool failed = false;
    try { f(); } catch (const std::runtime_error&) { failed = true; }
    assert(failed);
}

int main() {
    UnicodeText text("abc \xd7\x90\xd7\x91 ");
    auto line = text.visual_line(0, text.text().size());
    assert(line.paragraph_level == 0 && line.runs.size() == 3);
    assert(line.runs[0].start == 0 && line.runs[0].length == 4 && line.runs[0].level == 0);
    assert(line.runs[1].start == 4 && line.runs[1].length == 4 && line.runs[1].level == 1);
    assert(line.runs[2].start == 8 && line.runs[2].length == 1 && line.runs[2].level == 0);
    must_fail([&] { (void)text.visual_line(5, 1); });
    must_fail([&] { (void)text.visual_line(0, text.text().size() + 1); });
    auto empty_line = text.visual_line(0, 0);
    assert(empty_line.runs.empty() && empty_line.paragraph_level == 0);

    // The digits inherit an RTL paragraph, even when they form a separate line.
    // Resolving just the digits would instead choose an LTR paragraph.
    UnicodeText rtl("\xd7\x90\xd7\x91 123");
    auto digits = rtl.visual_line(5, 3);
    assert(digits.paragraph_level == 1 && digits.runs.size() == 1);
    assert(digits.runs[0].start == 5 && digits.runs[0].length == 3 && digits.runs[0].level == 2);
    UnicodeText isolated("123");
    assert(isolated.visual_line(0, 3).paragraph_level == 0);
    auto digits_parts = rtl.visual_parts(5, 3, {{5, 3, 42}});
    assert(digits_parts.paragraph_level == 1 && digits_parts.parts.size() == 1);
    assert(digits_parts.parts[0].index == 42 && digits_parts.parts[0].level == 2);

    // The style spans within the RTL run must also be visited in visual order.
    UnicodeText styled("ab \xd7\x90\xd7\x91 cd");
    auto parts = styled.visual_parts(0, styled.text().size(),
                                    {{0, 3, 0}, {3, 2, 1}, {5, 2, 2}, {7, 3, 3}});
    assert(parts.parts.size() == 4);
    assert(parts.parts[0].index == 0 && parts.parts[1].index == 2);
    assert(parts.parts[2].index == 1 && parts.parts[3].index == 3);
    assert(parts.parts[1].level % 2 && parts.parts[2].level % 2);
    must_fail([&] { (void)styled.visual_parts(0, 10, {{0, 3, 0}, {4, 6, 1}}); });
    must_fail([&] { (void)styled.visual_parts(0, 10, {{0, 11, 0}}); });

    UnicodeText breaks("a\xcc\x81 b\r\nx");
    assert((breaks.grapheme_breaks() == std::vector<std::size_t>{0, 3, 4, 5, 7, 8}));
    auto opportunities = breaks.line_breaks();
    assert(opportunities.front().offset == 0 && opportunities.back().offset == 8);
    assert(std::any_of(opportunities.begin(), opportunities.end(),
                       [](const Boundary& b) { return b.offset == 7 && b.mandatory; }));
    must_fail([&] { (void)breaks.visual_line(0, breaks.text().size()); });
    must_fail([&] { (void)breaks.visual_parts(0, 8, {{0, 8, 0}}); });
    must_fail([&] { (void)breaks.visual_parts(0, 3, {{0, 1, 0}, {1, 2, 1}}); });
    must_fail([&] { (void)breaks.visual_parts(0, 1, {{0, 1, 0}}); });
    assert(breaks.visual_parts(0, 3, {{0, 3, 0}}).parts.size() == 1);
    assert((breaks.grapheme_breaks() == breaks.grapheme_breaks()));
    assert(breaks.line_breaks().size() == breaks.line_breaks().size());

    UnicodeText cjk("\xe4\xb8\xad\xe6\x96\x87");
    auto cjk_breaks = cjk.line_breaks("zh");
    assert(std::any_of(cjk_breaks.begin(), cjk_breaks.end(),
                       [](const Boundary& b) { return b.offset == 3 && !b.mandatory; }));
    assert(cjk.visual_parts(0, 3, {{0, 3, 0}}, "zh").parts.size() == 1);
    UnicodeText separate("\xd7\x90\nabc");
    assert(separate.visual_parts(0, 2, {{0, 2, 0}}).paragraph_level == 1);
    assert(separate.visual_parts(3, 3, {{3, 3, 0}}).paragraph_level == 0);
    must_fail([&] { (void)separate.visual_parts(0, 6, {{0, 6, 0}}); });

    UnicodeText empty("");
    assert((empty.grapheme_breaks() == std::vector<std::size_t>{0}));
    assert(empty.visual_line(0, 0).runs.empty());
    assert(empty.visual_parts(0, 0, {}).parts.empty());
    UnicodeText nul(std::string("a\0b", 3));
    assert(nul.text().size() == 3 && nul.grapheme_breaks().back() == 3);
    UnicodeText supplementary("x\xf0\x9f\x98\x80y");
    assert((supplementary.grapheme_breaks() == std::vector<std::size_t>{0, 1, 5, 6}));
    must_fail([&] { (void)supplementary.visual_line(2, 1); });
    must_fail([] { UnicodeText invalid(std::string("\xff", 1)); });
}
