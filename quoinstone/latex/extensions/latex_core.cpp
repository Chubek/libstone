#include "latex_core.h"
#include "../../include/quotex/quotex.h"
#include "../../core/expander.h"

namespace quotex {

const char* LatexCoreExtension::name() const { return "latex-core"; }
const char* LatexCoreExtension::version() const { return "0.2.0"; }
void LatexCoreExtension::initialize(Engine& engine) {
    auto& expander = engine.expander();
    expander.define("LaTeX", "QuoTeX LaTeX compatibility");
    expander.define("TeX", "QuoTeX");
    expander.define("today", "");
    expander.define("ldots", "...");
    expander.define("dots", "...");
}

} // namespace quotex
