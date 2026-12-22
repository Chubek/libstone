#ifndef QUOTEX_CORE_POSTSCRIPT_OUTPUT_H
#define QUOTEX_CORE_POSTSCRIPT_OUTPUT_H

#include <cstddef>
#include <string>

namespace quotex {

class Engine;
class PageBuilder;

struct PostScriptResult {
    std::string source;
    std::string error;
    std::size_t pages = 0;
    explicit operator bool() const { return error.empty(); }
};

// Render the builder's existing pages, validating them with Quoinstone's
// in-process PostScript VM. No files are read or written.
PostScriptResult render_postscript(PageBuilder& pages);

// Parse and typeset using the supplied engine's subsystems, then ship out.
// This deliberately does not run Engine's domil preprocessing or hooks.
PostScriptResult compile_postscript(Engine& engine, const std::string& source);

} // namespace quotex
#endif
