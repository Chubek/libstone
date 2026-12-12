// Build the checked-in Amalgam8 frontend using a project-specific work budget.
#include "Amalgam8Base.hpp"
#include "Publication.hpp"

#include <iostream>

int main(int argc, char** argv) {
    if (argc != 3 || std::string_view(argv[1]) != "--api" ||
        am8::fs::path(argv[2]).extension() != ".am8") {
        std::cerr << "usage: amalgam8 --api SOURCE.am8\n";
        return 2;
    }
    am8::fs::path input(argv[2]);
    auto output = input;
    output.replace_extension(".hpp");
    am8::Options options;
    options.limits.source_bytes = 512 * 1024;
    options.limits.rewrites = 8192;
    options.limits.expansion_work = 128 * 1024 * 1024;
    try {
        am8::publish(output, am8::compile_file(input, options).source);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
