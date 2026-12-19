#include <postscript/session.hpp>
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <string>
#include <string_view>

namespace {

using quoinstone::postscript::Session;

void check(Session& session, std::string_view input, std::string_view stack,
           std::string_view error = {}, std::size_t offset = 0) {
    const auto result = session.evaluate(input);
    if (result.stack != stack || result.error != error || result.offset != offset) {
        std::cerr << "Input: " << input << "\nExpected: " << stack << " (" << error
                  << " at " << offset << ")\nActual: " << result.stack << " ("
                  << result.error << " at " << result.offset << ")\n";
        assert(false);
    }
}

void storage_and_aliases() {
    Session session;
    check(session, "/a [1 false 3] def /d 1 dict def d /old 7 put "
                   "/tail a 1 2 getinterval def /s (abc) def /vm save def", "");
    check(session, "a 0 42 put tail 0 9 put d /old undef d /new 8 put "
                   "d /extra 9 put s 0 90 put /new 13 def "
                   "false a 0 1 getinterval vm restore "
                   "a tail d d maxlength s userdict /new known",
          "false [1] [1 false 3] [false 3] << /old 7 >> 1 (Zbc) false");

    check(session, "clear /cyclic 1 array def cyclic 0 cyclic put /vm save def "
                   "cyclic 0 [8] put cyclic vm restore dup 0 get eq", "true");
    check(session, "clear /g gstate def /vm save def "
                   "19 setlinewidth g currentgstate pop vm restore "
                   "g setgstate currentlinewidth", "1");
    check(session, "clear /d 1 dict def /vm save def "
                   "d readonly wcheck d wcheck vm restore d wcheck", "false false true");
    check(session, "clear /a 65535 array def /vm save def "
                   "a 65534 99 put vm restore a 65534 get", "null");
}

void stack_validation() {
    Session session;
    check(session, "restore", "", "stackunderflow");
    check(session, "false restore", "false", "typecheck", 6);
    check(session, "clear /a [1] def /old save def a 0 2 put [] old restore",
          "[] --nostringval--", "invalidrestore", 48);
    check(session, "a 0 get", "[] --nostringval-- 2");
    check(session, "pop exch pop restore a 0 get", "1");

    check(session, "clear /old save def 0 dict begin old restore",
          "--nostringval--", "invalidrestore", 37);
    check(session, "end restore", "");
    check(session, "/d 0 dict def /old save def d begin old restore currentdict d eq end",
          "true");

    check(session, "clear /old save def {old restore} exec",
          "--nostringval--", "invalidrestore", 34);
    check(session, "restore", "");
    check(session, "/body {pop old restore} def /old save def [1] /body load forall",
          "--nostringval--", "invalidrestore", 57);
    check(session, "restore", "");
    check(session, "/body {old restore} def /old save def body", "");
    check(session, "/old save def (old restore) cvx exec",
          "--nostringval--", "invalidrestore", 32);
    check(session, "restore", "");
    check(session, "<< /EndPage {pop pop old restore true} >> setpagedevice "
                   "/old save def [] showpage", "[]", "invalidrestore", 73);
    check(session, "pop old restore", "");
}

void nested_saves() {
    Session session;
    check(session, "/a [1] def /old save def a 0 2 put /inner save def "
                   "a 0 3 put inner restore a 0 get old restore a 0 get", "2 1");
    check(session, "clear /old save def a 0 2 put /inner save def a 0 3 put "
                   "old restore a 0 get userdict /inner known", "1 false");
    check(session, "clear /old save def save old restore",
          "--nostringval-- --nostringval--", "invalidrestore", 29);
    check(session, "exch pop restore", "");
    check(session, "save dup restore dup type", "--nostringval-- savetype");
    check(session, "pop restore", "--nostringval--", "invalidrestore", 4);
    check(session, "clear save dup cvx dup 3 1 roll eq exch restore", "true");

    check(session, "clear /old save def 14 {save pop} repeat save", "", "limitcheck", 41);
    check(session, "old restore save restore", "");

    Session limited({1});
    check(limited, "false save", "false", "stackoverflow", 6);
    check(limited, "pop save restore", "");
}

void graphics_global_and_files() {
    Session session;
    check(session, "1 2 moveto 3 setlinewidth gsave 4 setlinewidth /s save def "
                   "9 setlinewidth grestore currentlinewidth gsave 8 setlinewidth "
                   "grestoreall currentlinewidth gsave 6 setlinewidth "
                   "s restore currentlinewidth currentpoint grestore currentlinewidth",
          "4 4 4 1.0 2.0 3");
    check(session, "clear true setglobal /g [1] def false setglobal /s save def "
                   "g 0 2 put true setglobal true setpacking [9] s restore "
                   "g currentglobal {1} type", "[9] [2] false arraytype");
    check(session, "clear 1 setobjectformat /s save def 3 setobjectformat "
                   "s restore currentobjectformat", "1");

    check(session, "clear /bytes 20 string def /s save def bytes /ASCIIHexEncode filter "
                   "(Hi) writestring s restore bytes 0 5 getinterval", "(4869>)");
    check(session, "clear /f (312032>) /ASCIIHexDecode filter def /s save def "
                   "f token pop s restore f token", "1 2 true");
    check(session, "clear /s save def (00>) /ASCIIHexDecode filter s restore",
          "--file-- --nostringval--", "invalidrestore", 49);
    check(session, "exch pop restore", "");

    const std::string type3 =
        "<< /FontType 3 /FontMatrix [1 0 0 1 0 0] /FontBBox [0 0 1 1] "
        "/Encoding [] /BuildChar {pop pop 1 0 setcharwidth} >>";
    check(session, "clear /Old " + type3 + " definefont pop /s save def "
                   "/Old undefinefont /New " + type3 + " definefont pop "
                   "s restore /Old findfont /FontType get", "3");
    check(session, "/New findfont", "3 /New", "invalidfont", 5);
    check(session, "clear /f " + type3 + " def /s save def /Temp f definefont pop "
                   "s restore f /FID known f {setfont} stopped exch pop", "false true");
    check(session, "clear /Temp f definefont dup setfont /FontType get", "3");
}

} // namespace

int main() {
    storage_and_aliases();
    stack_validation();
    nested_saves();
    graphics_global_and_files();
}
