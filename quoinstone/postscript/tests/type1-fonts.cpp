#include <postscript/output.hpp>
#include <postscript/session.hpp>

#undef NDEBUG
#include <cassert>
#include <cmath>
#include <iostream>

namespace {

using namespace quoinstone::postscript;

void check(Session& session, std::string source, std::string_view stack,
           std::string_view error = {}) {
    const auto result = session.evaluate(source);
    if (result.stack != stack || result.error != error) {
        std::cerr << source << "\nstack=[" << result.stack << "] error=[" << result.error << "]\n";
        assert(false);
    }
}

} // namespace

int main() {
    PageCollector pages(1);
    SessionOptions options;
    options.output = &pages;
    Session session(options);
    check(session, "/Helvetica /Font resourcestatus", "2 -1 true");
    check(session, "clear 0 (Helvetica*) { pop 1 add } 127 string /Font resourceforall", "4");
    check(session, "clear (Helvetica) findfont dup /Helvetica /Font findresource eq "
                   "exch dup /FontType get exch /Encoding get StandardEncoding eq "
                   "/Helvetica /Font resourcestatus", "true 1 true 1 -1 true");
    check(session, "clear /Symbol findfont /Encoding get 65 get "
                   "/ZapfDingbats findfont /Encoding get 65 get", "/Alpha /a10");
    const struct { const char* name; const char* width; } samples[] = {
        {"Courier", "1200.0"}, {"Courier-Bold", "1200.0"},
        {"Courier-Oblique", "1200.0"}, {"Courier-BoldOblique", "1200.0"},
        {"Helvetica", "1611.0"}, {"Helvetica-Bold", "1666.0"},
        {"Helvetica-Oblique", "1611.0"}, {"Helvetica-BoldOblique", "1666.0"},
        {"Times-Roman", "1666.0"}, {"Times-Bold", "1722.0"},
        {"Times-Italic", "1444.0"}, {"Times-BoldItalic", "1556.0"},
        {"Symbol", "1490.0"}, {"ZapfDingbats", "1468.0"},
    };
    for (const auto& font : samples) {
        check(session, std::string("clear /") + font.name +
                       " findfont 1000 scalefont setfont (AW) stringwidth",
              std::string(font.width) + " 0.0");
    }
    check(session, "clear /Helvetica findfont [2 3 0 2 0 0] makefont setfont "
                   "(W) stringwidth", "1.888 2.832");
    check(session, "clear /Helvetica findfont 1000 scalefont setfont "
                   "(\\000) stringwidth (AW) stringwidth", "278.0 0.0 1611.0 0.0");
    // Ghostscript with the same URW face gives this unhinted path and width.
    // Keep a preexisting subpath and combine a translation with font scaling.
    check(session, "clear newpath 0 0 moveto 1 1 lineto 10 20 moveto "
                   "(O) false charpath pathbbox currentpoint", "0.0 -3.0 752.0 761.0 788.0 20.0");
    check(session, "clear newpath 0 -30 1000 100 setbbox 0 0 moveto (O) true charpath",
          "(O) true", "rangecheck");
    check(session, "clear currentpoint", "0.0 0.0");
    check(session, "clear showpage", "");
    assert(pages.pages().size() == 1 && pages.pages()[0].marks.empty());
    pages.clear();
    check(session, "/Helvetica findfont 1000 scalefont setfont "
                   "1 0 0 setrgbcolor 10 20 moveto (O ) show currentpoint showpage",
          "1066.0 20.0");
    assert(pages.pages().size() == 1 && pages.pages()[0].marks.size() == 1);
    const auto& mark = pages.pages()[0].marks[0];
    assert(mark.operation == PaintOperation::fill && mark.color[0] == 1);
    assert(mark.path.front().operation == PathOperation::move_to);
    assert(std::abs(mark.path.front().points[0] - 399) < 1e-8);
    assert(std::abs(mark.path.front().points[1] - 761) < 1e-8);
    bool cubic = false;
    int closed = 0;
    for (const auto& segment : mark.path) {
        if (segment.operation == PathOperation::curve_to) cubic = true;
        if (segment.operation == PathOperation::close_path) ++closed;
    }
    assert(cubic && closed == 2);

    check(session, "clear save /Helvetica findfont pop restore "
                   "true setglobal /Helvetica /Font undefineresource false setglobal "
                   "/Helvetica /Font resourcestatus", "2 -1 true");
    check(session, "clear /UnknownFont findfont", "/UnknownFont", "invalidfont");
    session.reset();
    check(session, "/Helvetica /Font resourcestatus", "2 -1 true");
    check(session, "clear save /Helvetica findfont exch restore /Helvetica findfont eq "
                   "/Helvetica /Font resourcestatus currentglobal", "true 1 -1 true false");

    // The existing host catalog shadows the configured system face.
    options.resources = {{"Font", "Helvetica",
        "<< /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 0 0] "
        "/Encoding //StandardEncoding /BuildGlyph { pop pop 1 0 setcharwidth } >>"}};
    Session overridden(options);
    check(overridden, "/Helvetica findfont /FontType get", "3");
}
