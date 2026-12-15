#include "latex_runtime.h"
#include "../include/domtex/domtex.h"
#include "../core/expander.h"
#include "../extensions/extensions.h"
#include "../ezvizz/ezvizz.h"
#include "../g3/g3_extension.h"
#include "extensions/latex_core.h"
#include "extensions/latex_graphics.h"
#include "../domscript/domscript_bindings.h"

#include <fstream>
#include <iterator>
#include <cctype>
#include <unordered_map>
#include <vector>
#include <filesystem>

namespace domtex {

struct LatexRuntime::Impl {
    Engine& engine;
    ExtensionManager extension_manager;
    DomscriptBindings domscript;
    bool installed = false;

    explicit Impl(Engine& value) : engine(value), domscript(value) {}
};

LatexRuntime::LatexRuntime(Engine& engine)
    : impl_(std::make_unique<Impl>(engine)) {}

LatexRuntime::~LatexRuntime() = default;

void LatexRuntime::install() {
    if (impl_->installed) return;
    impl_->extension_manager.register_extension(std::make_unique<LatexCoreExtension>());
    impl_->extension_manager.register_extension(std::make_unique<LatexGraphicsExtension>());
    impl_->extension_manager.register_extension(std::make_unique<EzvizzExtension>());
    impl_->extension_manager.register_extension(std::make_unique<G3Extension>());
    impl_->extension_manager.initialize_all(impl_->engine);

    auto& expander = impl_->engine.expander();
    expander.define("documentclass", "", {"options", "class"});
    expander.define("usepackage", "", {"options", "packages"});
    expander.define("title", "", {"title"});
    expander.define("author", "", {"author"});
    expander.define("date", "", {"date"});
    expander.define("maketitle", "");
    expander.define("section", "#1", {"title"});
    expander.define("subsection", "#1", {"title"});
    expander.define("textbf", "#1", {"text"});
    expander.define("textit", "#1", {"text"});
    expander.define("emph", "#1", {"text"});
    expander.define("texttt", "#1", {"text"});
    expander.define("textrm", "#1", {"text"});
    expander.define("textsf", "#1", {"text"});
    expander.define("textsc", "#1", {"text"});
    expander.define("textnormal", "#1", {"text"});
    expander.define("textmd", "#1", {"text"});
    expander.define("underline", "#1", {"text"});
    expander.define("textsuperscript", "^#1", {"text"});
    expander.define("textsubscript", "_#1", {"text"});
    expander.define("textcolor", "#2", {"color", "text"});
    expander.define("colorbox", "#2", {"color", "text"});
    expander.define("frac", "#1/#2", {"numerator", "denominator"});
    expander.define("sqrt", "sqrt(#1)", {"radicand"});
    expander.define("includegraphics", "#2", {"options", "graphic"});
    expander.define("begin", "", {"environment"});
    expander.define("end", "", {"environment"});
    expander.define("footnote", " (#1)", {"text"});
    expander.define("cite", "[#1]", {"key"});
    expander.define("ref", "#1", {"label"});
    expander.define("url", "#1", {"url"});
    expander.define("href", "#2", {"url", "text"});
    expander.define("quad", " ", {});
    expander.define("qquad", "  ", {});
    expander.define("ldots", "...", {});
    expander.define("dots", "...", {});

    impl_->domscript.initialize();
    impl_->domscript.load_standard_libraries();
    impl_->installed = true;
}

static bool consume_group(const std::string& source, size_t& pos, char open,
                          char close, std::string& value) {
    if (pos >= source.size() || source[pos] != open) return false;
    const size_t start = ++pos;
    int depth = 1;
    while (pos < source.size() && depth > 0) {
        if (source[pos] == open) ++depth;
        else if (source[pos] == close) --depth;
        ++pos;
    }
    if (depth != 0) return false;
    value = source.substr(start, pos - start - 1);
    return true;
}

static std::string expand_script_blocks(const std::string& source, DomscriptBindings& domscript) {
    return domscript.expand_script_blocks(source, /*handle_legacy_domscript=*/true);
}

// Module roots holding domlatex.* libraries (mirrors
// ensure_domtex_module_path in domscript_bindings.cpp).
static std::vector<std::string> domlatex_module_roots() {
    std::vector<std::string> roots;
#ifdef DOMWEAVE_SOURCE_DIR
    roots.emplace_back(std::string(DOMWEAVE_SOURCE_DIR) +
                       "/domimpl/domtex/domlatex/stdlib");
#endif
#ifdef DOMLATEX_STDLIB_DIR
    roots.emplace_back(DOMLATEX_STDLIB_DIR);
#endif
    return roots;
}

static bool domlatex_module_available(const std::string& name) {
    for (const auto& root : domlatex_module_roots()) {
        std::error_code ec;
        const std::string path =
            root + "/domlatex/" + name + "/" + name + ".doml";
        if (std::filesystem::is_regular_file(path, ec)) return true;
    }
    return false;
}

// Collect class/package names from the raw preamble so their
// domlatex.* modules can be imported before any domil block runs.
// Names without a shipped module (standard LaTeX classes like
// article, packages like graphicx) are silently ignored.
static std::vector<std::string> scan_preamble_modules(const std::string& source) {
    std::vector<std::string> names;
    auto record = [&](const std::string& raw) {
        size_t begin = 0;
        while (begin < raw.size()) {
            while (begin < raw.size() &&
                   std::isspace(static_cast<unsigned char>(raw[begin]))) {
                ++begin;
            }
            size_t end = begin;
            while (end < raw.size() && (std::isalnum(static_cast<unsigned char>(raw[end])) ||
                                        raw[end] == '_')) {
                ++end;
            }
            if (end > begin) {
                const std::string name = raw.substr(begin, end - begin);
                bool known = false;
                for (const auto& prev : names) {
                    if (prev == name) {
                        known = true;
                        break;
                    }
                }
                if (!known) names.push_back(name);
            }
            while (end < raw.size() && raw[end] != ',') ++end;
            begin = (end < raw.size()) ? end + 1 : end;
        }
    };
    for (const char* command : {"\\documentclass", "\\usepackage"}) {
        const std::string tag = command;
        size_t pos = 0;
        while ((pos = source.find(tag, pos)) != std::string::npos) {
            size_t cursor = pos + tag.size();
            while (cursor < source.size() &&
                   std::isspace(static_cast<unsigned char>(source[cursor]))) {
                ++cursor;
            }
            std::string optional;
            if (cursor < source.size() && source[cursor] == '[') {
                if (!consume_group(source, cursor, '[', ']', optional)) {
                    ++pos;
                    continue;
                }
                while (cursor < source.size() &&
                       std::isspace(static_cast<unsigned char>(source[cursor]))) {
                    ++cursor;
                }
            }
            std::string arg;
            if (cursor >= source.size() || source[cursor] != '{' ||
                !consume_group(source, cursor, '{', '}', arg)) {
                ++pos;
                continue;
            }
            record(arg);
            pos = cursor;
        }
    }
    return names;
}

static void import_preamble_modules(const std::string& source,
                                    DomscriptBindings& domscript) {
    for (const auto& name : scan_preamble_modules(source)) {
        if (!domlatex_module_available(name)) continue;
        domscript.execute_module("domlatex." + name);
    }
}

static std::string normalize_latex(const std::string& source) {
    std::string out;
    std::unordered_map<std::string, std::string> metadata;
    size_t pos = 0;
    while (pos < source.size()) {
        if (source[pos] == '%') {
            while (pos < source.size() && source[pos] != '\n') ++pos;
            if (pos < source.size()) out.push_back('\n');
            continue;
        }
        if (source[pos] != '\\') {
            out.push_back(source[pos++]);
            continue;
        }
        size_t name_end = pos + 1;
        while (name_end < source.size() &&
               std::isalpha(static_cast<unsigned char>(source[name_end]))) ++name_end;
        if (name_end == pos + 1) {
            // TeX escaped punctuation (e.g. \&, \%, \{).
            if (name_end < source.size()) {
                const char escaped = source[name_end++];
                if (escaped == '\\') out.push_back('\n');
                else out.push_back(escaped);
                pos = name_end;
            } else {
                out.push_back('\\');
                ++pos;
            }
            continue;
        }
        const std::string command = source.substr(pos + 1, name_end - pos - 1);
        size_t cursor = name_end;
        while (cursor < source.size() && std::isspace(static_cast<unsigned char>(source[cursor]))) ++cursor;
        std::string arg, optional;
        const bool has_optional = cursor < source.size() && source[cursor] == '[' &&
                                  consume_group(source, cursor, '[', ']', optional);
        (void)has_optional;
        const bool has_arg = cursor < source.size() && source[cursor] == '{' &&
                             consume_group(source, cursor, '{', '}', arg);

        if (command == "documentclass" || command == "usepackage" ||
            command == "label" || command == "input" || command == "include") {
            pos = cursor;
            continue;
        }
        if (command == "title" || command == "author" || command == "date") {
            metadata[command] = has_arg ? arg : std::string{};
            pos = cursor;
            continue;
        }
        if (command == "maketitle") {
            if (!metadata["title"].empty()) out += "\\section{" + metadata["title"] + "}\n";
            if (!metadata["author"].empty()) out += metadata["author"] + "\n";
            if (!metadata["date"].empty()) out += metadata["date"] + "\n";
            pos = name_end;
            continue;
        }
        if (command == "begin" || command == "end") {
            std::string env = has_arg ? arg : std::string{};
            if (env == "document") {
                pos = cursor;
                continue;
            }
            if (env == "itemize" || env == "enumerate") {
                out += (command == "begin") ? "\n" : "\n";
                pos = cursor;
                continue;
            }
            if (env == "tabular" || env == "tabularx" || env == "array") {
                pos = cursor;
                continue;
            }
            if (env == "abstract") {
                if (command == "begin") out += "\\textit{Abstract:} ";
                else out += "\n";
                pos = cursor;
                continue;
            }
            if (env == "quote" || env == "quotation" || env == "center" ||
                env == "flushleft" || env == "flushright") {
                out += "\n";
                pos = cursor;
                continue;
            }
        }
        if (command == "item") {
            out += "\n- ";
            pos = name_end;
            continue;
        }
        if (command == "chapter") {
            out += "\\section";
            pos = name_end;
            continue;
        }
        if (command == "par" || command == "newline" || command == "linebreak") {
            out += "\n";
            pos = name_end;
            continue;
        }
        if (command == "textwidth" || command == "linewidth" || command == "columnwidth") {
            out += "1em";
            pos = name_end;
            continue;
        }
        out.append(source, pos, name_end - pos);
        pos = name_end;
    }
    return out;
}

static bool validate_latex(const std::string& source) {
    int braces = 0;
    int brackets = 0;
    std::vector<std::string> environments;
    for (size_t pos = 0; pos < source.size();) {
        if (source[pos] == '%') {
            while (pos < source.size() && source[pos] != '\n') ++pos;
            continue;
        }
        if (source[pos] == '\\' && pos + 1 < source.size() &&
            (source[pos + 1] == '{' || source[pos + 1] == '}')) {
            pos += 2;
            continue;
        }
        if (source[pos] == '{') {
            ++braces;
            ++pos;
            continue;
        }
        if (source[pos] == '[') {
            ++brackets;
            ++pos;
            continue;
        }
        if (source[pos] == ']') {
            if (--brackets < 0) return false;
            ++pos;
            continue;
        }
        if (source[pos] == '}') {
            if (--braces < 0) return false;
            ++pos;
            continue;
        }
        if (source.compare(pos, 7, "\\begin{") == 0 ||
            source.compare(pos, 5, "\\end{") == 0) {
            const bool begin = source.compare(pos, 7, "\\begin{") == 0;
            const size_t start = pos + (begin ? 7 : 5);
            const size_t close = source.find('}', start);
            if (close == std::string::npos || close == start) return false;
            const std::string env = source.substr(start, close - start);
            if (begin) {
                environments.push_back(env);
            } else {
                if (environments.empty() || environments.back() != env) return false;
                environments.pop_back();
            }
            pos = close + 1;
            continue;
        }
        if (source[pos] == '\\') {
            pos += (pos + 1 < source.size() && std::isalpha(
                static_cast<unsigned char>(source[pos + 1]))) ? 1 : 2;
            while (pos < source.size() &&
                   std::isalpha(static_cast<unsigned char>(source[pos]))) ++pos;
            continue;
        }
        ++pos;
    }
    return braces == 0 && brackets == 0 && environments.empty();
}

bool LatexRuntime::compile_string(const std::string& source) {
    install();
    import_preamble_modules(source, impl_->domscript);
    auto packaged = preprocess_packages(source);
    auto expanded = expand_script_blocks(packaged, impl_->domscript);
    if (!validate_latex(expanded)) return false;
    auto stripped = normalize_latex(expanded);
    return impl_->engine.compile_string(impl_->engine.expander().expand(stripped));
}

bool LatexRuntime::compile_file(const std::string& path) {
    std::ifstream input(path);
    if (!input) return false;
    std::string source((std::istreambuf_iterator<char>(input)),
                       std::istreambuf_iterator<char>());
    const std::string& saved_path = impl_->engine.output_path();
    if (saved_path.empty()) {
        std::filesystem::path p(path);
        auto fmt = impl_->engine.output_format();
        std::string ext;
        switch (fmt) {
            case Engine::OutputFormat::PDF:      ext = ".pdf";   break;
            case Engine::OutputFormat::HTML:     ext = ".html";  break;
            case Engine::OutputFormat::EPUB:     ext = ".epub";  break;
            case Engine::OutputFormat::XHTML:    ext = ".xhtml"; break;
            case Engine::OutputFormat::Markdown: ext = ".md";    break;
            case Engine::OutputFormat::PlainText: ext = ".txt";  break;
        }
        p.replace_extension(ext);
        impl_->engine.set_output_path(p.string());
    }
    return compile_string(source);
}

ExtensionManager& LatexRuntime::extensions() {
    install();
    return impl_->extension_manager;
}

DomscriptBindings& LatexRuntime::domscript() {
    install();
    return impl_->domscript;
}

} // namespace domtex
