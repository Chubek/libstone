#include "../typography.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

using quoinstone::document::typography::bidi_line;
using quoinstone::document::typography::BidiLine;

static void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static void covers(std::string_view input, const BidiLine& line) {
    std::string seen(input.size(), '\0');
    for (const auto& run : line.runs) {
        check(run.length && run.start <= input.size() && run.length <= input.size() - run.start,
              "bidi run outside input");
        for (auto i = run.start; i < run.start + run.length; ++i)
            check(!seen[i]++, "overlapping bidi runs");
    }
    for (char byte : seen) check(byte == 1, "bidi runs omit input bytes");
}

int main() try {
    auto empty = bidi_line("");
    check(empty.runs.empty() && !empty.rtl, "empty line");
    const std::string ltr = "abc \xD7\x90\xD7\x91\xD7\x92 xyz";
    auto mixed = bidi_line(ltr);
    covers(ltr, mixed);
    check(!mixed.rtl && mixed.runs.size() == 3, "mixed LTR run count");
    check(ltr.substr(mixed.runs[1].start, mixed.runs[1].length) == "\xD7\x90\xD7\x91\xD7\x92" &&
          mixed.runs[1].rtl, "Hebrew run or UTF-8 byte offsets");
    const std::string rtl = "\xD7\x90\xD7\x91\xD7\x92 123";
    auto reversed = bidi_line(rtl);
    covers(rtl, reversed);
    check(reversed.rtl && reversed.runs.size() == 2 &&
          rtl.substr(reversed.runs.front().start, reversed.runs.front().length) == "123" &&
          !reversed.runs.front().rtl, "RTL visual run order");
    const std::string multiple = "a\xE2\x80\xA9\xD7\x90";
    auto paragraphs = bidi_line(multiple);
    covers(multiple, paragraphs);
    check(!paragraphs.rtl && paragraphs.runs.back().rtl, "multiple paragraphs");
    const std::string emoji = "A \xF0\x9F\x98\x80 \xD7\x90";
    covers(emoji, bidi_line(emoji));
    const std::string isolated = "start \xE2\x81\xA7\xD7\x90\xD7\x91\xE2\x81\xA9 end";
    auto isolate_runs = bidi_line(isolated);
    covers(isolated, isolate_runs);
    check(!isolate_runs.rtl, "isolate changed outer paragraph direction");
    bool isolate_rtl = false;
    for (const auto& run : isolate_runs.runs) isolate_rtl |= run.rtl;
    check(isolate_rtl, "RTL isolate was not resolved");
    const std::string neutral = "123 (456)";
    auto neutral_runs = bidi_line(neutral);
    covers(neutral, neutral_runs);
    check(!neutral_runs.rtl, "neutral paragraph should default to LTR");
    namespace ty=quoinstone::document::typography;
    // The second visual line starts with Latin text, but must inherit
    // the paragraph's first-strong RTL base level.
    const std::string wrapped="אבג Latin 123";
    ty::BidiParagraph paragraph(wrapped,10);
    auto tail=paragraph.line(10+wrapped.find("Latin"),9);
    check(tail.rtl,"wrapped line changed paragraph direction");
    check(tail.runs.front().start>=10+wrapped.find("Latin"),"line byte offsets not absolute");
    check(!bidi_line("Latin 123").rtl,"standalone line sanity");
    bool split=false, outside=false;
    try { (void)paragraph.line(11,1); } catch(const std::invalid_argument&) { split=true; }
    try { (void)paragraph.line(9,1); } catch(const std::out_of_range&) { outside=true; }
    check(split,"bidi line accepted a split UTF-8 scalar");
    check(outside,"bidi line accepted an out-of-range offset");
    auto has_break=[](const auto& points,size_t byte,bool hyphen){
        for(const auto& p:points)if(p.offset==byte&&p.hyphen==hyphen)return true;
        return false;
    };
    check(has_break(ty::break_opportunities("漢字","ja"),3,false),"CJK break missing");
    check(!has_break(ty::break_opportunities("A\xCC\x81 B","ja"),1,false),"combining mark split");
    check(!has_break(ty::break_opportunities("A\xC2\xA0" "B","ja"),3,false),"NBSP split");
    check(has_break(ty::break_opportunities("ab\xC2\xAD" "cd","ja"),4,true),"soft hyphen missing");
    bool forced=false;
    for(auto p:ty::break_opportunities("a\xE2\x80\xA8" "b","ja"))forced|=p.offset==4&&p.mandatory;
    check(forced,"Unicode mandatory line break missing");
    auto english=ty::break_opportunities("hyphenation","en");
    auto other=ty::break_opportunities("hyphenation","zz");
    bool dictionary=false;for(auto p:english)dictionary|=p.hyphen;
    check(dictionary,"bundled English Liang patterns not applied");
    for(auto p:other)check(!p.hyphen,"guessed foreign word hyphenation");
    check(ty::preferred_font_names("ja",HB_SCRIPT_HAN)!=ty::preferred_font_names("ko",HB_SCRIPT_HAN),"font locale not reflected");
    bool invalid = false;
    try { (void)bidi_line(std::string("\xC0\x80", 2)); }
    catch (const std::runtime_error&) { invalid = true; }
    check(invalid, "invalid UTF-8 must fail");
    std::cout << "typography tests passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
