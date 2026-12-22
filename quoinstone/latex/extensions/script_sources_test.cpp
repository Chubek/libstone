#include "script_sources.hpp"

#include <cassert>
#include <stdexcept>
#include <string>

template<class F> void fails(F f) {
    bool failed = false;
    try { f(); } catch (const std::runtime_error&) { failed = true; }
    assert(failed);
}

int main() {
    quoinlatex::ScriptSources scripts;
    scripts.add_class("article", "return 'CLASS'");
    scripts.add_package("demo", "return 'PACKAGE'");
    assert(scripts.transform("\\quoinclass{article} \\quoinpackage{demo} "
                             "\\quoinccamr{return string.upper('ok')}") ==
           "CLASS PACKAGE OK");
    assert(scripts.transform("% \\quoinclass{bad}\n\\% \\quoinccamrx{bad}") ==
           "% \\quoinclass{bad}\n\\% \\quoinccamrx{bad}");
    assert(scripts.transform("\\quoinccamr{return '{x}'}") == "{x}");
    assert(scripts.transform("\\quoinccamr{return [[\\quoinclass{article}]]}") ==
           "\\quoinclass{article}");
    fails([&] { scripts.transform("\\quoinclass{missing}"); });
    fails([&] { scripts.transform("\\quoinccamr{return 3}"); });
    fails([&] { scripts.transform("\\quoinccamr{return )}"); });
    fails([&] { scripts.transform("\\quoinccamr{return 'x'"); });
    fails([&] { scripts.transform("\\quoinpackage x"); });
}
