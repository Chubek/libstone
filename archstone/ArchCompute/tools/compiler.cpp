#include <archcompute/compiler.hpp>
#include <array>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: archcompute-compile-c99 FILE\n";
        return 2;
    }
    try {
        constexpr std::size_t max_bytes = 1u << 20;
        std::ifstream input(argv[1], std::ios::binary);
        if (!input)
            throw std::runtime_error("cannot open ComputeIR input");

        std::string source;
        std::array<char, 4096> chunk;
        while (input.read(chunk.data(), chunk.size()) || input.gcount()) {
            const auto bytes = static_cast<std::size_t>(input.gcount());
            if (bytes > max_bytes - source.size())
                throw std::runtime_error("ComputeIR input size limit");
            source.append(chunk.data(), bytes);
        }
        if (input.bad() || !input.eof())
            throw std::runtime_error("cannot read ComputeIR input");
        const auto module = archcompute::compile_c99_v1(archcompute::parse_program(source));
        if (!(std::cout << module.header << std::flush))
            throw std::runtime_error("cannot write C99 header");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "archcompute-compile-c99: " << error.what() << '\n';
        return 1;
    }
}
