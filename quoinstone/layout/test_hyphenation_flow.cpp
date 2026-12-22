#ifdef NDEBUG
#undef NDEBUG
#endif
#include "smt_line_break.h"
#include "../core/hyphenation.h"

#include <cassert>
#include <string>

// Integration example: explicitly measured monospaced word with a visible
// hyphen. The application still owns measurement and node construction.
int main() {
    quotex::Hyphenator hyphenator;
    const std::string word = "abcd";
    hyphenator.set_exception(word, {2});
    const auto offsets = hyphenator.hyphenate(word);
    assert(offsets.size() == 1 && offsets[0] == 2);

    using namespace quotex::layout;
    const std::vector<Breakpoint> points{
        {0, BreakKind::start},
        {static_cast<std::size_t>(offsets[0]), BreakKind::hyphen},
        {word.size(), BreakKind::end}};
    const std::vector<Line> lines{
        {0, 1, 3, 1}, // "ab-" includes the visible hyphen
        {1, 2, 2, 1}, // "cd"
        {0, 2, 4, 0}};
    const auto split = break_lines(points, lines, 3);
    assert(split.status == Status::success && split.cost == 2);
    assert((split.lines == std::vector<std::size_t>{0, 1}));
    const auto unsplit = break_lines(points, lines, 4);
    assert(unsplit.status == Status::success && unsplit.cost == 0);
    assert((unsplit.lines == std::vector<std::size_t>{2}));
}
