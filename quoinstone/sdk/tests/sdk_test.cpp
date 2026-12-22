#include "../quointex_sdk.h"
#include "../../latex/quoinlatex.h"

#include <cassert>
#include <stdexcept>
#include <string>

int main() {
    quointex::SDK sdk;
    sdk.define("hello", "Hello, #1!", {"name"});
    assert(sdk.is_defined("hello"));
    assert(sdk.prepare("\\hello{world}") == "Hello, world!");
    sdk.add_transform([](const std::string& s) { return s + "\\hello{SDK}"; });
    std::string passed;
    assert(!sdk.compile("", [&](const std::string& s) {
        passed = s;
        return false;
    }));
    assert(passed == "Hello, SDK!");
    bool threw = false;
    try { sdk.define("", ""); } catch (const std::invalid_argument&) { threw = true; }
    assert(threw);

    quoinlatex::Runtime latex;
    latex.sdk().define("greeting", "Hi #1", {"name"});
    const auto source = "\\documentclass[11pt]{article}\n"
                        "\\begin{document}\\section{Intro}"
                        "\\greeting{Ada} \\emph{works}\\end{document}";
    assert(latex.compile(source, [&](const std::string& s) {
        passed = s;
        return true;
    }));
    assert(passed == "\n\nIntro\nHi Ada works");
    assert(latex.prepare("\\begin{other}x\\end{other}") ==
           "\\begin{other}x\\end{other}");
    assert(latex.prepare("\\\\begin{document}") == "\\\\begin{document}");
}
