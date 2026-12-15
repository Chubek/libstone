// ╔═══════════════════════════════════════════════════════════════════════════╗
// ║  DOMTeX — CLI entry point                                                ║
// ╚═══════════════════════════════════════════════════════════════════════════╝

#include "cli_options.h"
#include "repl.h"
#include "../include/domtex/domtex.h"

#include <iostream>
#include <cstdlib>

int main(int argc, char** argv) {
    auto opts = domtex::parse_cli_options(argc, argv);

    // Create the engine
    domtex::Engine engine;

    // Set output format
    engine.set_output_format(static_cast<domtex::Engine::OutputFormat>(opts.output_format));
    engine.set_output_path(opts.output_path);

    // Interactive REPL mode
    if (opts.repl || opts.input_files.empty()) {
        domtex::REPL repl(engine);
        if (!opts.no_banner) {
            std::cout << "DOMTeX v0.1.0 — A Modern TeX Implementation\n";
            std::cout << "Type \\quit to exit, \\help for help\n";
        }
        repl.run();
        return 0;
    }

    // Compile input files
    bool success = true;
    for (const auto& file : opts.input_files) {
        if (!engine.compile(file)) {
            std::cerr << "Error compiling " << file << "\n";
            success = false;
            if (opts.halt_on_error) break;
        }
    }

    return success ? 0 : 1;
}
