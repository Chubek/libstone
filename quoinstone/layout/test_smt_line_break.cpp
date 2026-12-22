#ifdef NDEBUG
#undef NDEBUG
#endif
#include "smt_line_break.h"
#include <cassert>

using namespace quotex::layout;

int main() {
    // The second position represents a caller-provided hyphenation point;
    // edge widths already account for the printed hyphen.
    const std::vector<Breakpoint> points{{0, BreakKind::start},
        {3, BreakKind::hyphen}, {6, BreakKind::ordinary}, {10, BreakKind::end}};
    const std::vector<Line> lines{{0, 1, 4, 2}, {1, 3, 7, 2},
        {0, 2, 6, 5}, {2, 3, 4, 5}, {0, 3, 11, 0}};
    const auto best = break_lines(points, lines, 7);
    assert(best.status == Status::success && best.cost == 4);
    assert((best.lines == std::vector<std::size_t>{0, 1}));
    assert(break_lines(points, lines, 3).status == Status::no_layout);
    assert(break_lines(points, lines, 7, 0).status == Status::unknown);
    assert(break_lines(points, {{0, 4, 1, 1}}, 7).status == Status::invalid_input);
    assert(break_lines({{0, BreakKind::start}, {0, BreakKind::end}}, {}, 7).status
           == Status::invalid_input);
    const auto overflow = break_lines(points,
        {{0, 1, 1, UINT64_MAX}, {1, 3, 1, 1}}, 7);
    assert(overflow.status == Status::unknown);
    const auto ties = break_lines(points,
        {{0, 2, 1, 1}, {0, 1, 1, 1}, {1, 3, 1, 1}, {2, 3, 1, 1}}, 7);
    assert((ties.lines == std::vector<std::size_t>{1, 2}));
}
