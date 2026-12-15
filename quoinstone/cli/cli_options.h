#ifndef DOMTEX_CLI_CLI_OPTIONS_H
#define DOMTEX_CLI_CLI_OPTIONS_H

#include <string>
#include <vector>
#include <memory>

namespace domtex {

enum class OutputFormat {
    PDF,
    HTML,
    EPUB,
    XHTML,
    Markdown,
    PlainText,
};

struct CLIOptions {
    // Input files
    std::vector<std::string> input_files;

    // Output
    std::string output_path;
    OutputFormat output_format = OutputFormat::PDF;

    // Compilation
    bool incremental = false;
    bool draft_mode = false;
    bool halt_on_error = false;
    int interaction_mode = 3; // errorstopmode

    // Format
    std::string format;       // e.g., "domtex", "domscriptlatex"
    std::string fmt_file;     // precompiled format file

    // Domscript
    std::vector<std::string> domscript_scripts;  // scripts to execute
    std::string domscript_entry;                  // entry point

    // Plugins
    std::vector<std::string> plugins;       // plugin paths to load
    std::vector<std::string> disabled_extensions;

    // Output options
    bool tagged_pdf = false;
    bool pdf_a = false;
    std::string css_path;
    std::string html_template;
    std::string epub_version = "3.0";

    // Debug
    bool verbose = false;
    bool trace = false;
    bool show_stats = false;

    // Interactive
    bool repl = false;
    bool no_banner = false;

    // Job
    std::string job_name;
    std::string aux_directory;
    int max_pages = 0;
};

// Parse command-line arguments using DomCLI. LaTeX mode requires input files.
CLIOptions parse_cli_options(int argc, char** argv, bool latex_mode = false);

} // namespace domtex

#endif
