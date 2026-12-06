// Minimal batch driver for the Aurocks compiler library.  The standalone
// SynthML build uses an installed `aurocks` executable when one is available;
// when SynthML is built inside a tree that exports `aurocks_compiler`, this
// driver links the library directly instead.

#include <aurocks/API.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::string read_stream(std::istream &stream)
{
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

void usage()
{
    std::cerr << "usage: synthml-aurocks [-o FILE] GRAMMAR\n";
}

} // namespace

int main(int argc, char **argv)
{
    std::string input;
    std::string output;
    for (int i = 1; i < argc; i++) {
        std::string argument = argv[i];
        if (argument == "-h" || argument == "--help") {
            usage();
            return 0;
        }
        if ((argument == "-o" || argument == "--output") && i + 1 < argc) {
            output = argv[++i];
            continue;
        }
        if (!argument.empty() && argument[0] == '-' && argument != "-") {
            usage();
            return 2;
        }
        if (!input.empty()) {
            usage();
            return 2;
        }
        input = argument;
    }
    if (input.empty()) {
        usage();
        return 2;
    }

    std::string source;
    if (input == "-") {
        source = read_stream(std::cin);
        input = "<stdin>";
    } else {
        std::ifstream file(input, std::ios::binary);
        if (!file) {
            std::cerr << input << ": cannot read grammar\n";
            return 1;
        }
        source = read_stream(file);
    }

    aurocks_options options{};
    options.backend = "portable";
    options.algorithm = "earley";
    aurocks_result *result = aurocks_compile(source.data(), source.size(), &options);
    if (!result) {
        std::cerr << input << ": Aurocks compilation failed\n";
        return 1;
    }

    size_t diagnostic_count = aurocks_result_diagnostic_count(result);
    for (size_t i = 0; i < diagnostic_count; i++) {
        aurocks_diagnostic diagnostic{};
        if (!aurocks_result_diagnostic(result, i, &diagnostic)) continue;
        std::cerr << input << ":" << diagnostic.line << ":" << diagnostic.column << ": "
                  << (diagnostic.severity == AUROCKS_ERROR ? "error: " : "warning: ")
                  << (diagnostic.message ? diagnostic.message : "") << "\n";
    }

    if (!aurocks_result_ok(result)) {
        aurocks_result_destroy(result);
        return 1;
    }

    size_t length = 0;
    const char *generated = aurocks_result_source(result, &length);
    if (!generated) {
        aurocks_result_destroy(result);
        return 1;
    }

    if (output.empty() || output == "-") {
        std::cout.write(generated, static_cast<std::streamsize>(length));
    } else {
        std::ofstream file(output, std::ios::binary);
        if (!file) {
            std::cerr << output << ": cannot write output\n";
            aurocks_result_destroy(result);
            return 1;
        }
        file.write(generated, static_cast<std::streamsize>(length));
    }
    aurocks_result_destroy(result);
    return 0;
}
