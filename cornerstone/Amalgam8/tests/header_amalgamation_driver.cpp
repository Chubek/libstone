#include "Amalgamate.hpp"

#include <iostream>

int main(int argc, char** argv) {
    if (argc != 3) return 2;
    am8::AmalgamateOptions options;
    options.include_roots.push_back(argv[2]);
    options.external.insert("kept.h");
    try {
        std::cout << am8::amalgamate_header(argv[1], options);
    } catch (const am8::Error& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
