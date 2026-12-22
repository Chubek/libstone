#include <postscript/repl.hpp>
#include <postscript/vector_backend.hpp>

#include <exception>
#include <iostream>

int main() try {
    quoinstone::postscript::MillstoneRasterizer rasterizer;
    quoinstone::postscript::ReplOptions options;
    options.rasterizer = &rasterizer;
    return quoinstone::postscript::run_repl(options);
} catch (const std::exception& error) {
    std::cerr << "quoin-ps-repl: " << error.what() << '\n';
    return 2;
}
