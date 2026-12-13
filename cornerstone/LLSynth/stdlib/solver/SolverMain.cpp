#include "SolverBridge.h"

#include <iostream>
#include <string>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: llsynth-solver headstone|z3|cvc5 < script.smt2\n";
        return 2;
    }

    std::string script;
    char buffer[8192];
    while (std::cin.read(buffer, sizeof(buffer)) || std::cin.gcount()) {
        script.append(buffer, static_cast<std::size_t>(std::cin.gcount()));
    }
    if (std::cin.bad() || !std::cin.eof()) {
        std::cerr << "SMT solver: could not read script\n";
        return 1;
    }
    if (script.find('\0') != std::string::npos) {
        std::cerr << "SMT solver: NUL byte in script\n";
        return 1;
    }

    const char* transcript = llsynth_solver_run(script.c_str(), argv[1]);
    const char* error = llsynth_solver_error();
    if (*error) {
        std::cerr << "SMT solver: " << error << '\n';
        return 1;
    }
    std::cout << transcript << std::flush;
    return std::cout ? 0 : 1;
}
