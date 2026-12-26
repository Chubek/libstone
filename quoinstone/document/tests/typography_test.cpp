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
