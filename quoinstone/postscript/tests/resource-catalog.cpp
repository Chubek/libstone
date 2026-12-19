#include <postscript/output.hpp>
#include <postscript/session.hpp>

#undef NDEBUG
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

using namespace quoinstone::postscript;

namespace {
void check(Session& session, std::string_view source, std::string_view stack,
           std::string_view error = {}) {
    auto result = session.evaluate(source);
    if (result.stack != stack || result.error != error || !result.stdout_bytes.empty()) {
        std::cerr << source << "\nstack=[" << result.stack << "] error=[" << result.error
                  << "] stdout=[" << result.stdout_bytes << "]\n";
        assert(false);
    }
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    std::ifstream file(argv[1], std::ios::binary);
    assert(file);
    const std::string font{std::istreambuf_iterator<char>(file), {}};

    Session unconfigured;
    check(unconfigured, "/CatalogBox /Font resourcestatus", "false");
    check(unconfigured, "clear /CatalogBox findfont", "/CatalogBox", "invalidfont");

    PageCollector pages(1);
    SessionOptions options;
    options.output = &pages;
    options.resources = {
        {"Font", "CatalogBox", font},
        {"Generic", "HostFalse", "false % legal trailing comment\n"},
        {"Generic", "HostData", "<< /values [ /A false null <6100> ] >>"},
        {"Generic", "HostBad", "(should not print) print"},
        {"ProcSet", "HostBadType", "[1]"},
        {"Font", "BadFont", "<< /FontType 1 >>"},
    };
    Session session(options);
    options.resources.clear(); // The session owns its catalog.

    check(session, "/CatalogBox /Font resourcestatus", "2 -1 true");
    check(session, "clear (Catalog*) {cvn} 127 string /Font resourceforall "
                   "/CatalogBox /Font resourcestatus", "/CatalogBox 2 -1 true");
    check(session, "clear save /StandardEncoding [] def "
                   "(CatalogBox) findfont /Encoding get 65 get exch restore "
                   "/CatalogBox /Font resourcestatus currentglobal", "/A 1 -1 true false");
    check(session, "clear /CatalogBox findfont /CatalogBox /Font findresource eq",
                   "true");
    check(session, "clear /CatalogBox findfont 3 scalefont setfont (AA) stringwidth "
                   "10 20 moveto (A) show currentpoint showpage", "12.0 0.0 16.0 20.0");
    assert(pages.pages().size() == 1 && pages.pages()[0].marks.size() == 1);
    const auto& mark = pages.pages()[0].marks[0];
    assert(mark.operation == PaintOperation::fill && mark.path.size() == 4);
    assert(mark.path[0].operation == PathOperation::move_to);
    assert(mark.path[0].points[0] == 10 && mark.path[1].points[0] == 13);

    check(session, "clear /HostFalse true /Generic defineresource pop "
                   "true setglobal (HostFalse) /Generic findresource "
                   "false setglobal /HostFalse /Generic findresource", "false true");
    check(session, "clear /HostFalse /Generic undefineresource "
                   "/HostFalse /Generic resourcestatus", "1 -1 true");
    check(session, "clear true setglobal /HostFalse /Generic undefineresource false setglobal "
                   "/HostFalse /Generic resourcestatus", "2 -1 true");
    check(session, "clear /HostFalse /Generic findresource /HostFalse /Generic resourcestatus",
                   "false 1 -1 true");
    check(session, "clear /HostBad 1 /Generic defineresource pop "
                   "(Host*) {pop} 127 string /Generic resourceforall "
                   "(Host*) {cvn} 127 string /Generic resourceforall", "/HostBad /HostFalse /HostData");
    check(session, "clear /HostData /Generic findresource dup wcheck exch "
                   "/values get dup 0 get exch 1 get", "false /A false");

    check(session, "clear /HostBad /Generic undefineresource "
                   "7 /HostBad /Generic findresource", "7 /HostBad /Generic", "syntaxerror");
    check(session, "clear countdictstack currentglobal /HostBad /Generic resourcestatus",
                   "2 false 2 -1 true");
    check(session, "clear /HostBadType /ProcSet findresource", "/HostBadType /ProcSet", "typecheck");
    check(session, "clear /BadFont findfont", "/BadFont", "invalidfont");
    check(session, "clear (/etc/passwd) /Generic findresource",
                   "(/etc/passwd) /Generic", "undefinedresource");
    check(session, "clear (/etc/passwd) (r) file", "(/etc/passwd) (r)", "invalidfileaccess");
    check(session, "clear (CatalogBox) (r) file", "(CatalogBox) (r)", "invalidfileaccess");

    session.reset();
    check(session, "/CatalogBox /Font resourcestatus", "2 -1 true");
    check(session, "clear /CatalogBox findfont /FontType get", "3");

    SessionOptions bounded;
    bounded.stack_limit = 3;
    bounded.resources = {{"Generic", "R", "4"}};
    Session limited(bounded);
    check(limited, "false /R /Generic resourcestatus", "false /R /Generic", "stackoverflow");
    check(limited, "clear /R /Generic resourcestatus", "2 -1 true");

    bounded.resources.push_back(bounded.resources.front());
    try {
        Session duplicate(bounded);
        assert(false);
    } catch (const std::invalid_argument&) {}
}
