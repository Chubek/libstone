#include "ccamr/ccamr.hpp"

#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>

static std::string read_file(const char *path) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error(std::string("cannot read ") + path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    try {
        const auto program = "local M = (function()\n" + read_file(argv[1]) +
                             "\nend)()\n" + read_file(argv[2]);
        ccamr::State state;
        ccamr::run(state, program);
    } catch (const std::exception &error) {
        std::cerr << "closure cell test: " << error.what() << '\n';
        return 1;
    }
}
