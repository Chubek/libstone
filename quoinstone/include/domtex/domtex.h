// ╔═══════════════════════════════════════════════════════════════════════════╗
// ║  QuoTeX — Public API                                                     ║
// ╚═══════════════════════════════════════════════════════════════════════════╝

#ifndef QUOTEX_H
#define QUOTEX_H

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>
#include <memory>
#include <optional>

namespace quotex {

// Forward declarations
class Engine;
class Parser;
class Tokenizer;
class Expander;
class Typesetter;
class PageBuilder;
class FontManager;
class OutputDriver;
class LatexRuntime;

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

    // Rebuild every section of subsequent file compilations and refresh the cache.
    void set_force_rebuild(bool force);
    void set_cache_verbose(bool verbose);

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
    friend class LatexRuntime;
    bool compile_document(const std::string& source, const std::string& path,
                          const std::vector<std::size_t>& section_offsets, bool latex);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace quotex

#endif // QUOTEX_H
