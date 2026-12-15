#include "latex_core.h"
#include "../../include/domtex/domtex.h"
#include "../../core/expander.h"

namespace domtex {

const char* LatexCoreExtension::name() const { return "latex-core"; }
const char* LatexCoreExtension::version() const { return "0.2.0"; }
void LatexCoreExtension::initialize(Engine& engine) {
    auto& expander = engine.expander();
    expander.define("LaTeX", "DOMTeX LaTeX compatibility");
    expander.define("TeX", "DOMTeX");
    expander.define("today", "");
    expander.define("ldots", "...");
    expander.define("dots", "...");
}

} // namespace domtex
