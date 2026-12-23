#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include "moonpie/interop/mil.hpp"

int main(int argc, char** argv) {
    if (argc < 2 || argc > 3) {
        std::cerr << "usage: moonpie-igen <input.mil> [output.hpp]\n";
        return 1;
    }

    std::ifstream input(argv[1]);
    if (!input) {
        std::cerr << "failed to open input: " << argv[1] << '\n';
        return 1;
    }

    std::string source((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());

    try {
        const std::string header = moonpie::interop::generate_header_from_mil(source);

        if (argc == 3) {
            std::ofstream output(argv[2]);
            if (!output) {
                std::cerr << "failed to open output: " << argv[2] << '\n';
                return 1;
            }
            output << header;
            return 0;
        }

        std::cout << header;
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
