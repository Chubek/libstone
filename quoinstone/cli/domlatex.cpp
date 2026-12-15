#include "../include/domtex/domtex.h"
#include "../latex/latex_runtime.h"
#include "cli_options.h"

#include <iostream>

int main(int argc, char** argv) {
    const auto opts = domtex::parse_cli_options(argc, argv, true);

    domtex::Engine engine;
    engine.set_output_path(opts.output_path);
    engine.set_output_format(static_cast<domtex::Engine::OutputFormat>(opts.output_format));

    domtex::LatexRuntime runtime(engine);
    bool success = true;
    for (const auto& input : opts.input_files) {
        if (!runtime.compile_file(input)) {
            std::cerr << "Error compiling " << input << "\n";
            success = false;
        }
    }
    return success ? 0 : 1;
}
