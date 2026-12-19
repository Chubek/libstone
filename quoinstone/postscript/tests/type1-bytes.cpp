#include <postscript/output.hpp>
#include <postscript/session.hpp>

#undef NDEBUG
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace {

using namespace quoinstone::postscript;

void check(Session& session, std::string_view input, std::string_view stack,
           std::string_view error = {}) {
    const auto result = session.evaluate(input);
    if (result.stack != stack || result.error != error) {
        std::cerr << input << "\nstack=[" << result.stack << "] error=[" << result.error << "]\n";
        assert(false);
    }
}

void reject(SessionOptions options, std::string_view reason) {
    try {
        Session session(std::move(options));
        assert(false);
    } catch (const std::invalid_argument& error) {
        assert(std::string_view(error.what()).find(reason) != std::string_view::npos);
    }
}

#ifdef POSTSCRIPT_WITH_TYPE1
std::string read_font(const std::string& directory, const std::string& filename) {
    std::ifstream input(directory + "/" + filename, std::ios::binary);
    if (!input) input.open(directory + "/" + filename + ".t1", std::ios::binary);
    assert(input);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

void exercise_fixtures(const std::string& directory) {
    SessionOptions options;
    options.type1_fonts = {{"Pfa", read_font(directory, "TestT1-Regular.pfa")},
                           {"Pfb", read_font(directory, "TestT1-Regular.pfb")}};
    Session session(std::move(options));
    check(session, "/Pfa findfont /Encoding get dup length exch 65 get "
                   "/Pfa findfont 1000 scalefont setfont (A) stringwidth "
                   "/Pfb findfont 1000 scalefont setfont (A) stringwidth",
           "256 /.notdef 500.0 0.0 500.0 0.0");
    // PLRM §5.9.1: copy the parent without its FID, then install a new vector.
    // Use an interval to make sure validation and dispatch both honor the view.
    check(session, "clear /base /Pfa findfont def base dup length dict begin "
                   "{1 index /FID ne {def} {pop pop} ifelse} forall "
                   "/Encoding [0 /period /space /NoSuchGlyph 0] 1 3 getinterval def "
                   "currentdict end /Derived exch definefont /derived exch def "
                   "derived /CharStrings get base /CharStrings get eq "
                   "derived /Private get base /Private get eq "
                   "derived base ne derived wcheck derived /FID get type",
           "true true true false fonttype");
    check(session, "clear /Derived findfont derived eq /Derived /Font findresource derived eq "
                   "derived 1000 scalefont setfont (\\000\\001\\002\\003) stringwidth "
                   "0 0 moveto /period glyphshow currentpoint",
           "true true 1491.0 0.0 241.0 0.0");
    check(session, "clear derived dup length dict copy /candidate exch def "
                   "candidate /Encoding /ellipsis 1 packedarray put "
                   "candidate /FID null put "
                   "/Other candidate /Font defineresource dup candidate eq exch pop "
                   "/Other findfont dup /FID get type exch 1000 scalefont setfont (\\000) stringwidth",
           "true fonttype 723.0 0.0");
    check(session, "clear derived dup length dict copy /candidate exch def "
                   "candidate /Encoding [/period 7] put /Bad candidate {definefont} stopped "
                   "exch candidate eq 3 -1 roll /Bad eq "
                   "candidate wcheck candidate /FID get derived /FID get eq "
                   "/Bad /Font resourcestatus",
           "true true true true true false");
    check(session, "clear derived dup length dict copy /candidate exch def "
                   "candidate /Private /Pfb findfont /Private get put "
                   "/Bad candidate {definefont} stopped exch pop exch pop "
                   "candidate wcheck /Bad /Font resourcestatus",
           "true true false");

    check(session, "clear base dup length dict copy /candidate exch def "
                   "/vector [/.notdef] def candidate /Encoding vector put "
                   "/s save def vector 0 /period put /Temp candidate definefont "
                   "1000 scalefont setfont (\\000) stringwidth "
                   "s restore /Temp /Font resourcestatus candidate wcheck "
                   "candidate /FID get base /FID get eq vector 0 get",
           "241.0 0.0 false true true /.notdef");
    check(session, "clear /s save def /Derived candidate definefont pop "
                   "/Derived findfont candidate eq s restore /Derived findfont derived eq",
           "true true");
    check(session, "clear /s save def /Alias derived definefont derived eq "
                   "/Alias findfont derived eq s restore /Alias /Font resourcestatus "
                   "true setglobal /s save def "
                   "base dup length dict copy dup /Encoding [/period] put "
                   "/Global exch definefont s restore /Global findfont eq currentglobal",
           "true true false true true");
}

void exercise_urw(const std::string& directory) {
    // The test runner chooses these paths. The interpreter receives only bytes.
    const auto sans = read_font(directory, "NimbusSans-Regular");
    const auto symbols = read_font(directory, "StandardSymbolsPS");
    PageCollector pages(1);
    SessionOptions options;
    options.output = &pages;
    options.type1_fonts = {{"HostSans", sans}, {"HostSymbols", symbols}, {"Helvetica", symbols}};
    Session session(options);
    options.type1_fonts.clear();
    check(session, "/HostSans /Font resourcestatus "
                   "0 (Host*) { pop 1 add } 127 string /Font resourceforall", "2 -1 true 2");
    check(session, "clear (HostSans) findfont dup /HostSans /Font findresource eq "
                   "exch dup /FontName get exch /Encoding get StandardEncoding eq "
                   "/HostSans /Font resourcestatus", "true /HostSans true 1 -1 true");
    check(session, "clear /HostSymbols findfont dup /Encoding get 65 get "
                   "exch 1000 scalefont setfont (AW) stringwidth", "/Alpha 1490.0 0.0");
    check(session, "clear /Helvetica findfont /Encoding get 65 get", "/Alpha");
    check(session, "clear (HostSans) (r) file", "(HostSans) (r)", "invalidfileaccess");
    check(session, "clear /HostSans findfont 1000 scalefont setfont "
                   "(\\000) stringwidth 10 20 moveto (O) show currentpoint showpage",
          "278.0 0.0 788.0 20.0");
    assert(pages.pages().size() == 1 && pages.pages()[0].marks.size() == 1);
    assert(pages.pages()[0].marks[0].operation == PaintOperation::fill);
    check(session, "clear true setglobal /HostSans /Font undefineresource false setglobal "
                   "/HostSans /Font resourcestatus", "2 -1 true");
    session.reset();
    check(session, "/HostSans /Font resourcestatus /HostSans findfont 1000 scalefont setfont "
                   "(AW) stringwidth", "2 -1 true 1611.0 0.0");

    Session separate;
    check(separate, "/HostSans /Font resourcestatus", "false");
    check(separate, "clear /HostSans findfont", "/HostSans", "invalidfont");

    options.type1_fonts = {{"HostSans", sans}, {"HostSans", symbols}};
    reject(options, "duplicate");
    options.type1_fonts.pop_back();
    options.resources = {{"Font", "HostSans",
        "<< /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 0 0] "
        "/Encoding //StandardEncoding /BuildGlyph { pop pop 1 0 setcharwidth } >>"}};
    Session shadowed(options);
    check(shadowed, "/HostSans findfont /FontType get", "3");
}
#endif

} // namespace

int main(int argc, char** argv) {
    SessionOptions options;
    options.type1_fonts = {{"HostSans", "%!PS\n(Not a font) print\n"}};
#ifdef POSTSCRIPT_WITH_TYPE1
    reject(options, "malformed");
    options.type1_fonts = {{"Host Sans", "bytes"}};
    reject(options, "catalog entry");
    options.type1_fonts = {{"HostSans", ""}};
    reject(options, "catalog entry");
    options.type1_fonts = {{"HostSans", std::string(4 * 1024 * 1024 + 1, 'a')}};
    reject(options, "catalog entry");
    if (argc != 1) {
        assert(argc == 3);
        const std::string_view mode = argv[1];
        if (mode == "--fixtures") exercise_fixtures(argv[2]);
        else {
            assert(mode == "--urw");
            exercise_urw(argv[2]);
        }
    }
#else
    (void)argc;
    (void)argv;
    reject(options, "disabled");
#endif
    Session plain;
    check(plain, "(/usr/share/ghostscript/Resource/Font/NimbusSans-Regular) findfont",
          "(/usr/share/ghostscript/Resource/Font/NimbusSans-Regular)", "invalidfont");
}
