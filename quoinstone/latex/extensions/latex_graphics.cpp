#include "latex_graphics.h"
#include "../../include/quotex/quotex.h"
#include "../../core/expander.h"

namespace quotex {

const char* LatexGraphicsExtension::name() const { return "latex-graphics"; }
const char* LatexGraphicsExtension::version() const { return "0.1.0"; }
void LatexGraphicsExtension::initialize(Engine& engine) {
    engine.expander().define("includegraphics", "#2", {"options", "graphic"});
    engine.expander().define("caption", "#1", {"text"});
    engine.expander().define("label", "", {"name"});
}

} // namespace quotex
