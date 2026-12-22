#include "../include/quotex/quotex.h"
#include "../latex/latex_runtime.h"
#include "cli_options.h"

#include <iostream>

int main(int argc, char** argv) {
    const auto opts = quotex::parse_cli_options(argc, argv, true);

    quotex::Engine engine;
    engine.set_output_path(opts.output_path);
    engine.set_output_format(static_cast<quotex::Engine::OutputFormat>(opts.output_format));
    engine.set_force_rebuild(opts.force_rebuild);
    engine.set_cache_verbose(opts.verbose);

    quotex::LatexRuntime runtime(engine);
    bool success = true;
    for (const auto& input : opts.input_files) {
        if (!runtime.compile_file(input)) {
            std::cerr << "Error compiling " << input << "\n";
            success = false;
        }
    }
    return success ? 0 : 1;
}
