// ╔═══════════════════════════════════════════════════════════════════════════╗
// ║  DOMTeX — Public API                                                     ║
// ╚═══════════════════════════════════════════════════════════════════════════╝

#ifndef DOMTEX_H
#define DOMTEX_H

#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <optional>

namespace domtex {

// Forward declarations
class Engine;
class Parser;
class Tokenizer;
class Expander;
class Typesetter;
class PageBuilder;
class FontManager;
class OutputDriver;

// ═══════════════════════════════════════════════════════════════════
//  Engine — top-level orchestrator
// ═══════════════════════════════════════════════════════════════════

class Engine {
public:
    Engine();
    ~Engine();

    // Compile a TeX source file
    bool compile(const std::string& path);

    // Compile from a string
    bool compile_string(const std::string& source);

    // Set output format
    enum class OutputFormat { PDF, HTML, EPUB, XHTML, Markdown, PlainText };
    void set_output_format(OutputFormat fmt);
    OutputFormat output_format() const;
    void set_output_path(const std::string& path);
    const std::string& output_path() const;

    // Access subsystems
    Parser& parser();
    Expander& expander();
    Typesetter& typesetter();
    PageBuilder& page_builder();
    FontManager& font_manager();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace domtex

#endif // DOMTEX_H
