#include <ccamr/ccamr.hpp>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <variant>

static std::string read(const char* path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(std::string("cannot read ") + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

int main(int argc, char** argv) try {
    if (argc != 3) throw std::runtime_error("usage: scanner-runner scanner.lua test.lua");
    auto program = "local scan = (function()\n" + read(argv[1]) +
                   "\nend)()\n" + read(argv[2]);
    ccamr::Limits limits;
    limits.instructions = 1000000;
    auto result = ccamr::run(program, limits);
    auto ok = std::get_if<bool>(&result.storage());
    if (!ok || !*ok) throw std::runtime_error("scanner test did not return true");
    std::cout << "scanner passed\n";
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
