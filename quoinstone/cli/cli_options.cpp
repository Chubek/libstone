#include "cli_options.h"
#include <DomCLI.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <map>

namespace domtex {

namespace {

template <typename T>
void add_option(cli::App& app, const std::string& name, T& value,
                const std::string& help, char short_name = '\0') {
    app.option<T>(name, short_name, help).default_value(value).each(
        [&value](const cli::ArgumentBase&, std::string_view text) {
            value = cli::convert<T>(text);
        });
}

void add_multi_option(cli::App& app, const std::string& name,
                      std::vector<std::string>& values, const std::string& help) {
    app.option<std::string>(name, help).multi().each(
        [&values](const cli::ArgumentBase&, std::string_view text) {
            values.emplace_back(text);
        });
}

void add_flag(cli::App& app, const std::string& name, bool& value,
              const std::string& help, char short_name = '\0') {
    app.flag(name, short_name, help).each(
        [&value](const cli::ArgumentBase&, std::string_view text) {
            value = text.empty() || cli::convert<bool>(text);
        });
}

} // namespace

CLIOptions parse_cli_options(int argc, char** argv, bool latex_mode) {
    cli::App app{latex_mode ? "domlatex" : "domtex", "0.1.0"};
    app.description(latex_mode ? "DOMLaTeX — LaTeX compatibility frontend for DOMTeX"
                               : "DOMTeX — A Modern, Different Implementation of TeX");

    CLIOptions opts;

    // Input files (positional)
    auto& inputs = app.positional<std::string>("input", "TeX input files");
    inputs.multi();
    if (latex_mode) inputs.required();

    // Output
    add_option(app, "outfile", opts.output_path, "Output file path", 'o');
    app.option<std::string>("output-format", "Output format: pdf, html, epub, xhtml, markdown, text")
        .default_value("pdf").each([&opts](const cli::ArgumentBase&, std::string_view text) {
        const std::map<std::string, OutputFormat> formats{
            {"pdf", OutputFormat::PDF},
            {"html", OutputFormat::HTML},
            {"epub", OutputFormat::EPUB},
            {"xhtml", OutputFormat::XHTML},
            {"markdown", OutputFormat::Markdown},
            {"text", OutputFormat::PlainText},
        };
        std::string name(text);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        const auto format = formats.find(name);
        if (format == formats.end()) {
            throw cli::ParseError("invalid output format: " + std::string(text));
        }
        opts.output_format = format->second;
    });

    if (!latex_mode) {
        // Compilation
        add_flag(app, "incremental", opts.incremental, "Incremental compilation");
        add_flag(app, "draft", opts.draft_mode, "Draft mode");
        add_flag(app, "halt-on-error", opts.halt_on_error, "Halt on first error");
        add_option(app, "interaction", opts.interaction_mode, "Interaction mode (0-3)");

        // Format
        add_option(app, "format", opts.format, "Format name");
        add_option(app, "fmt-file", opts.fmt_file, "Precompiled format file");

        // Domscript
        add_multi_option(app, "domscript-script", opts.domscript_scripts, "Domscript script to execute");
        add_option(app, "domscript-entry", opts.domscript_entry, "Domscript entry point");

        // Plugins
        add_multi_option(app, "plugin", opts.plugins, "Plugin to load");
        add_multi_option(app, "disable-extension", opts.disabled_extensions, "Extension to disable");

        // Output options
        add_flag(app, "tagged-pdf", opts.tagged_pdf, "Enable tagged PDF");
        add_flag(app, "pdf-a", opts.pdf_a, "Enable PDF/A compliance");
        add_option(app, "css", opts.css_path, "CSS file for HTML output");
        add_option(app, "html-template", opts.html_template, "HTML template");
        add_option(app, "epub-version", opts.epub_version, "ePUB version");

        // Debug
        add_flag(app, "verbose", opts.verbose, "Verbose output", 'v');
        add_flag(app, "trace", opts.trace, "Trace execution");
        add_flag(app, "stats", opts.show_stats, "Show compilation statistics");

        // Interactive
        add_flag(app, "repl", opts.repl, "Start interactive REPL");
        add_flag(app, "no-banner", opts.no_banner, "Suppress banner");

        // Job
        add_option(app, "jobname", opts.job_name, "Job name");
        add_option(app, "aux-directory", opts.aux_directory, "Auxiliary files directory");
        add_option(app, "max-pages", opts.max_pages, "Maximum number of pages");
    }

    bool parsed = false;
    app.action([&](cli::Command&) {
        opts.input_files = inputs.all();
        parsed = true;
    });
    const int status = app.run(argc, argv);
    if (!parsed || status != 0) std::exit(status);

    return opts;
}

} // namespace domtex
