#include "latex_runtime.h"

#include "../include/quotex/quotex.h"
#include "extensions/script_sources.hpp"
#include "quoinlatex.h"

#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

int main() {
    quotex::Engine engine;
    engine.set_output_format(quotex::Engine::OutputFormat::PlainText);
    quotex::LatexRuntime latex(engine);
    std::ostringstream diagnostics;
    auto* previous = std::cerr.rdbuf(diagnostics.rdbuf());
    try {
        require(engine.compile_string("% \\begin{domil}\nplain"), "plain TeX");
        require(!engine.compile_string("\\begin % gap\n {domil}"), "obsolete plain block");
        require(!latex.compile_string("\\begin{document}\\begin{domscript}old"
                                      "\\end{domscript}\\end{document}"),
                "obsolete LaTeX block");
        require(!latex.compile_string("\\usepackage[theme=modern]{graphicx, domdesign}"),
                "obsolete package");
        require(latex.compile_string("\\documentclass{article}\\usepackage{graphicx}\n"
                                     "% \\usepackage{domdesign}\n"
                                     "\\begin{document}native\\end{document}"),
                "native LaTeX");
        require(!latex.compile_string("\\quoinccamr{return 'explicit'}"), "opt-in required");

        quoinlatex::ScriptSources scripts;
        scripts.add_package("demo", "return 'script package'");
        latex.set_source_transform([&](const std::string& text) { return scripts.transform(text); });
        require(latex.compile_string("\\quoinpackage{demo}\\quoinccamr{return ' inline'}"),
                "opt-in CCAMR");
        require(!latex.compile_string("\\quoinccamr{return 123}"), "CCAMR result type");
        require(!latex.compile_string("\\quoinxtl{set x hello}"), "Xtl needs its own adapter");

        quoinlatex::Runtime sdk;
        bool obsolete_rejected = false;
        try {
            sdk.prepare("\\begin{domil}legacy\\end{domil}");
        } catch (const std::runtime_error&) {
            obsolete_rejected = true;
        }
        require(obsolete_rejected, "SDK legacy detection");
        require(diagnostics.str().find("obsolete Domscript environment") != std::string::npos,
                "environment diagnostic");
        require(diagnostics.str().find("obsolete Domscript bridge") != std::string::npos,
                "package diagnostic");
        require(diagnostics.str().find("script must return a string") != std::string::npos,
                "script error diagnostic");
    } catch (const std::exception& error) {
        std::cerr.rdbuf(previous);
        std::cerr << error.what() << '\n' << diagnostics.str();
        return 1;
    }
    std::cerr.rdbuf(previous);
}
