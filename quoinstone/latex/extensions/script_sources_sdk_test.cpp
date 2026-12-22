#include "../quoinlatex.h"
#include "script_sources.hpp"

#include <cassert>
#include <memory>

int main() {
    quoinlatex::Runtime runtime;
    auto scripts = std::make_shared<quoinlatex::ScriptSources>();
    scripts->add_class("sample", "return [[\\textbf{class}]]");
    scripts->add_package("sample", "return 'package'");
    runtime.sdk().add_transform([scripts](const std::string& source) {
        return scripts->transform(source);
    });
    assert(runtime.prepare("\\quoinclass{sample} \\quoinpackage{sample} "
                           "\\quoinccamr{return 'inline'}") ==
           "class package inline");
}
