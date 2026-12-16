#include <postscript/repl.hpp>

#include <exception>
#include <iostream>

int main() try {
    return quoinstone::postscript::run_repl();
} catch (const std::exception& error) {
    std::cerr << "quoin-ps-repl: " << error.what() << '\n';
    return 2;
}
