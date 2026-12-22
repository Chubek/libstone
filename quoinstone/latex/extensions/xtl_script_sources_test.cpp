#include "../quoinlatex.h"
#include "xtl_script_sources.hpp"

#include <cassert>
#include <memory>
#include <stdexcept>

int main() {
    quoinlatex::Runtime runtime;
    auto scripts = std::make_shared<quoinlatex::XtlScriptSources>();
    scripts->add_class("demo", "set greeting hello");
    scripts->add_package("demo", "set greeting");
    runtime.sdk().add_transform([scripts](const std::string& input) {
        return scripts->transform(input);
    });
    assert(runtime.prepare("\\quoinxtlclass{demo} \\quoinxtlpackage{demo} "
                           "\\quoinxtl{set greeting world}") == "hello hello world");
    assert(scripts->transform("% \\quoinxtl{bad}\n\\quoinxtl{set greeting}") ==
           "% \\quoinxtl{bad}\nworld");
    bool failed = false;
    try { scripts->transform("\\quoinxtl{not_a_command}"); }
    catch (const std::runtime_error&) { failed = true; }
    assert(failed);
    failed = false;
    try { scripts->transform("\\quoinxtlpackage{missing}"); }
    catch (const std::runtime_error&) { failed = true; }
    assert(failed);
}
