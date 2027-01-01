#include <pascalp8/native.hpp>
#include <p8code/model.hpp>

#include <fstream>
#include <iostream>

namespace {

std::vector<std::uint8_t> read_object(const char* path) {
    std::ifstream input(path, std::ios::binary);
    p8code::require(bool(input), "cannot open input");
    std::vector<std::uint8_t> bytes;
    char buffer[4096];
    while (input.read(buffer, sizeof buffer) || input.gcount()) {
        const auto size = static_cast<std::size_t>(input.gcount());
        p8code::require(size <= p8code::max_bytes - bytes.size(), "input size limit");
        bytes.insert(bytes.end(), buffer, buffer + size);
    }
    p8code::require(input.eof() && !input.bad(), "input read error");
    return bytes;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "usage: pascal-p8-native INPUT.p8 [OUTPUT.s]\n";
        return 0;
    }
    try {
        p8code::require(argc == 2 || argc == 3, "usage: pascal-p8-native INPUT.p8 [OUTPUT.s]");
        const auto assembly = pascalp8::compile_native(read_object(argv[1]));
        if (argc == 2) {
            std::cout << assembly;
            std::cout.flush();
            p8code::require(bool(std::cout), "output write error");
        } else {
            // Decode, verify and generate completely before opening the destination.
            std::ofstream output(argv[2], std::ios::binary);
            p8code::require(bool(output), "cannot open output");
            output << assembly;
            output.close();
            p8code::require(bool(output), "output write error");
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "pascal-p8-native: " << error.what() << '\n';
        return 1;
    }
}
