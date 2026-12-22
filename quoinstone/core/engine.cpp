#include "../include/domtex/domtex.h"
#include "tokenizer.h"
#include "expander.h"
#include "parser.h"
#include "typesetter.h"
#include "page_builder.h"
#include "section_cache.h"
#include "script_syntax.h"
#include "../fonts/font_manager.h"
#include "../extensions/extensions.h"
#include "../output/output_driver.h"
#include "../output/pdf_output.h"
#include "../output/html_output.h"
#include "../output/epub_output.h"

#include <fstream>
#include <iterator>
#include <filesystem>
#include <iostream>
#include <unordered_map>
#include <utility>

namespace quotex {

namespace {

struct TextOutputDriver final : OutputDriver {
    explicit TextOutputDriver(Engine::OutputFormat format) : format(format) {}

    void begin_document(const std::string& title, const PageSpec& spec) override {
        buffer.clear();
        (void)spec;
        if (format == Engine::OutputFormat::Markdown) {
            buffer += "# " + title + "\n\n";
        } else {
            buffer += title + "\n\n";
        }
    }

    void end_document() override {}

    void begin_page(int page_number) override { (void)page_number; }
    void end_page() override {}

    void output_node(const TypesetNode& node) override {
        buffer += node.text;
        for (const auto& child : node.children) {
            if (child) output_node(*child);
        }
    }

    void set_output_path(const std::string& path) override { output_path = path; }

    void set_metadata(const std::string& key, const std::string& value) override {
        if (!key.empty()) metadata[key] = value;
    }

    void flush() override {
        if (output_path.empty()) return;
        std::ofstream out(output_path, std::ios::binary | std::ios::trunc);
        if (out) out << buffer;
    }

    Engine::OutputFormat format;
    std::string output_path;
    std::string buffer;
    std::unordered_map<std::string, std::string> metadata;
};

std::string default_output_extension(Engine::OutputFormat format) {
    switch (format) {
        case Engine::OutputFormat::PDF: return ".pdf";
        case Engine::OutputFormat::HTML: return ".html";
        case Engine::OutputFormat::EPUB: return ".epub";
        case Engine::OutputFormat::XHTML: return ".xhtml";
        case Engine::OutputFormat::Markdown: return ".md";
        case Engine::OutputFormat::PlainText: return ".txt";
    }
    return ".out";
}

std::unique_ptr<OutputDriver> make_output_driver(Engine::OutputFormat format) {
    switch (format) {
        case Engine::OutputFormat::PDF:
            return std::make_unique<PDFOutput>();
        case Engine::OutputFormat::HTML:
            return std::make_unique<HTMLOutput>();
        case Engine::OutputFormat::EPUB:
            return std::make_unique<EPUBOutput>();
        case Engine::OutputFormat::XHTML: {
            auto html = std::make_unique<HTMLOutput>();
            html->set_xhtml(true);
            return html;
        }
        case Engine::OutputFormat::Markdown:
        case Engine::OutputFormat::PlainText:
            return std::make_unique<TextOutputDriver>(format);
    }
    return std::make_unique<TextOutputDriver>(Engine::OutputFormat::PlainText);
}

std::string derive_output_path(const std::string& input_path, Engine::OutputFormat format) {
    std::filesystem::path path(input_path);
    path.replace_extension(default_output_extension(format));
    return path.string();
}

} // namespace

struct Engine::Impl {
    Tokenizer tokenizer;
    Expander expander;
    FontManager font_manager;
    PageBuilder page_builder;
    ExtensionManager extensions;
    Parser parser;
    Typesetter typesetter;
    OutputFormat output_format = OutputFormat::PDF;
    std::string output_path;
    bool force_rebuild = false;
    bool cache_verbose = false;
    Impl()
        : tokenizer(),
          expander(),
          font_manager(),
          page_builder(),
          extensions(),
          parser(tokenizer, expander),
          typesetter(font_manager, page_builder) {}
};

Engine::Engine() : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

bool Engine::compile(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string source((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return compile_document(source, path, {}, false);
}

bool Engine::compile_string(const std::string& source) {
    return compile_document(source, {}, {}, false);
}

bool Engine::compile_document(const std::string& source, const std::string& path,
                              const std::vector<std::size_t>& section_offsets, bool latex) {
    try {
        check_script_syntax(source);
    } catch (const std::runtime_error& error) {
        std::cerr << "quotex: " << error.what() << '\n';
        return false;
    }
    SectionBuild sections(path, latex, impl_->force_rebuild);
    auto node = sections.build(source, section_offsets, impl_->tokenizer,
                               impl_->parser, impl_->typesetter);
    const bool incremental = static_cast<bool>(node);
    if (incremental) {
        impl_->typesetter.layout_document(*node);
    } else {
        impl_->tokenizer.set_input(source);
        auto ast = impl_->parser.parse();
        if (!ast) return false;
        node = impl_->typesetter.typeset(*ast);
    }
    std::vector<std::unique_ptr<TypesetNode>> pages;
    if (node) pages.push_back(std::move(node));
    impl_->page_builder.build_pages(pages);
    auto driver = make_output_driver(impl_->output_format);
    if (!impl_->output_path.empty()) {
        driver->set_output_path(impl_->output_path);
    } else if (!path.empty()) {
        driver->set_output_path(derive_output_path(path, impl_->output_format));
    }
    impl_->page_builder.shipout(*driver, &impl_->extensions);
    sections.publish();
    if (impl_->cache_verbose && !path.empty()) {
        std::cerr << path << ": section cache: ";
        if (incremental) {
            std::cerr << sections.reused() << " reused, " << sections.rebuilt() << " rebuilt";
            if (impl_->force_rebuild) std::cerr << " (forced)";
        } else {
            std::cerr << "full build";
        }
        std::cerr << '\n';
    }
    return true;
}

void Engine::set_force_rebuild(bool force) { impl_->force_rebuild = force; }
void Engine::set_cache_verbose(bool verbose) { impl_->cache_verbose = verbose; }

void Engine::set_output_format(OutputFormat fmt) { impl_->output_format = fmt; }
Engine::OutputFormat Engine::output_format() const { return impl_->output_format; }
void Engine::set_output_path(const std::string& path) { impl_->output_path = path; }
const std::string& Engine::output_path() const { return impl_->output_path; }

Parser& Engine::parser() { return impl_->parser; }
Expander& Engine::expander() { return impl_->expander; }
Typesetter& Engine::typesetter() { return impl_->typesetter; }
PageBuilder& Engine::page_builder() { return impl_->page_builder; }
FontManager& Engine::font_manager() { return impl_->font_manager; }

} // namespace quotex
