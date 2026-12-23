#include <TTyUtils/TTyUtils-Terminal.hpp>
#include <cassert>
#include <string>

int main() {
    using namespace ttyutils::term;
    Emulator e(4, 10);
    e.feed("abcdef\x1b[1;3H\x1b[2@");
    assert(e.screen()[0] == "ab  cdef  ");
    e.feed("\x1b[2P");
    assert(e.screen()[0] == "abcdef    ");
    e.feed("\x1b[4hZ\x1b[4l");
    assert(e.screen()[0] == "abZcdef   ");
    e.feed("\x1b[2;1H\x1b(0lqk\x1b(B");
    assert(e.screen()[1].starts_with("┌─┐"));
    e.feed("\x1b[3;1H\x1b[3g\x1b[3;5H\x1bH\x1b[3;1H\tX");
    assert(e.screen()[2][4] == 'X');
    e.feed("\x1b[3;2H\x1b[38:2::1:2:3mQ");
    assert((e.cells().at(2, 1).foreground == ttytk::color::Rgb{1,2,3}));
    e.feed("\x1b[2;4r\x1b[?6h\x1b[1;1H");
    assert(e.cursor_row() == 1);
    std::string reports;
    e.on_response([&](std::string_view value) { reports += value; });
    e.feed("\x1b[6n\x1b[?6$p\x1b[?2004h\x1b[?2004$p");
    assert(reports == "\x1b[1;1R\x1b[?6;1$y\x1b[?2004;1$y");
    reports.clear();
    e.feed("\x1bP$q" "r\x1b\\");
    assert(reports == "\x1bP1$r2;4r\x1b\\");
    assert(e.paste("hi\x1b[201~") == "\x1b[200~hi[201~\x1b[201~");
    e.feed("\x1b[?1h\x1b[?1004h\x1b[5 q");
    assert(e.arrow('A') == "\x1bOA" && e.focus(true) == "\x1b[I" && e.cursor_style() == 5);
    e.feed("\x1b[?1049hALT\x1b[?1049l");
    assert(e.screen()[0] == "abZcdef   " && e.cursor_row() == 1);
    e.feed("\x1b" "c");
    assert(e.cursor_row() == 0 && e.screen()[0] == "          " && e.arrow('A') == "\x1b[A");
    e.feed("界x\x1b[1;2H\x1b[P");
    assert(!e.cells().at(0, 0).continuation && !e.cells().at(0, 1).continuation);
    e.feed("\x1b[2;1H\x1b[2L");
    assert(e.screen()[1] == "          ");
    e.feed("\x1b[2;1Hq\x1b[3b");
    assert(e.screen()[1].starts_with("qqqq"));
    auto copy = e;
    copy.feed("\x1b[2J");
    assert(e.screen()[1].starts_with("qqqq") && copy.screen()[1] == "          ");
}
