#include "emit.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

extern "C" {
void *parse_synthml_file(const char *input);
const char *parse_synthml_file_error(void);
void synthml_set_input(const char *text);
struct synthml_arena;
struct synthml_arena *synthml_arena_get(void);
void synthml_arena_init(struct synthml_arena *arena);
void synthml_arena_destroy(struct synthml_arena *arena);
}

namespace {

constexpr const char *kVersion = "0.1.0";

std::string program_name = "synthml";

void usage(std::ostream &out)
{
    out << "Usage: " << program_name << " [--emit-llsynth FILE|-] INPUT\n"
        << "       " << program_name << " --check INPUT\n"
        << "       " << program_name << " --version\n"
        << "       " << program_name << " --help\n"
        << "\n"
        << "Translate SynthML (.synthml) into LLSynth (.llsynth).\n"
        << "\n"
        << "  --emit-llsynth FILE   write translated source to FILE ('-' for stdout)\n"
        << "  --check               parse and validate without writing\n"
        << "  --version             print the translator version\n"
        << "  --help                print this help\n"
        << "\n"
        << "INPUT may be '-' to read standard input.\n";
}

int fail_usage(const std::string &message)
{
    std::cerr << program_name << ": " << message << "\n";
    usage(std::cerr);
    return 2;
}

void report_location(const std::string &file, const std::string &input, size_t offset,
                     const std::string &message)
{
    size_t line = 1, column = 1;
    if (offset > input.size()) offset = input.size();
    for (size_t i = 0; i < offset; i++) {
        if (input[i] == '\n') {
            line++;
            column = 1;
        } else {
            column++;
        }
    }
    std::cerr << file << ":" << line << ":" << column << ": " << message << "\n";
}

std::string read_stream(std::istream &stream)
{
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

} // namespace

int main(int argc, char **argv)
{
    std::string input_name;
    std::string output_name;
    std::string source;
    bool check = false;
    bool have_output = false;

    for (int i = 1; i < argc; i++) {
        std::string argument = argv[i];
        if (argument == "--help" || argument == "-?") {
            usage(std::cout);
            return 0;
        }
        if (argument == "--version") {
            std::cout << "synthml " << kVersion << "\n";
            return 0;
        }
        if (argument == "--check") {
            check = true;
            continue;
        }
        if (argument == "--emit-llsynth") {
            if (i + 1 >= argc) return fail_usage("--emit-llsynth requires a file name");
            output_name = argv[++i];
            have_output = true;
            continue;
        }
        if (argument.rfind("--emit-llsynth=", 0) == 0) {
            output_name = argument.substr(std::strlen("--emit-llsynth="));
            have_output = true;
            if (output_name.empty()) return fail_usage("--emit-llsynth requires a file name");
            continue;
        }
        if (argument == "--") {
            for (i++; i < argc; i++) {
                if (!input_name.empty()) return fail_usage("exactly one input file is required");
                input_name = argv[i];
            }
            break;
        }
        if (!argument.empty() && argument[0] == '-' && argument != "-")
            return fail_usage("unknown option '" + argument + "'");
        if (!input_name.empty()) return fail_usage("exactly one input file is required");
        input_name = argument;
    }

    if (input_name.empty()) return fail_usage("missing input file");
    if (check && have_output) return fail_usage("--check cannot be combined with --emit-llsynth");

    if (input_name == "-") {
        source = read_stream(std::cin);
        input_name = "<stdin>";
    } else {
        std::ifstream file(input_name, std::ios::binary);
        if (!file) {
            std::cerr << input_name << ":1:1: cannot read input file\n";
            return 1;
        }
        source = read_stream(file);
    }

    synthml_arena_init(synthml_arena_get());
    synthml_set_input(source.c_str());
    void *tree = parse_synthml_file(source.c_str());
    if (!tree) {
        const char *error = parse_synthml_file_error();
        size_t offset = 0;
        std::string detail = "parse error";
        if (error && error >= source.c_str() && error <= source.c_str() + source.size()) {
            offset = static_cast<size_t>(error - source.c_str());
            size_t end = offset;
            while (end < source.size() && end - offset < 40 && source[end] != '\n') end++;
            std::string snippet = source.substr(offset, end - offset);
            for (char &ch : snippet) {
                if (ch == '\t' || ch == '\r') ch = ' ';
            }
            if (snippet.empty() && offset >= source.size()) detail = "unexpected end of input";
            else if (!snippet.empty()) detail += " near '" + snippet + "'";
        } else {
            offset = source.size();
            detail = "unexpected end of input";
        }
        report_location(input_name, source, offset, detail);
        synthml_arena_destroy(synthml_arena_get());
        return 1;
    }

    std::string translated;
    try {
        translated = synthml::emit_llsynth(tree, input_name);
    } catch (const synthml::EmitError &error) {
        std::cerr << error.file << ":" << error.line << ":" << error.column << ": " << error.message << "\n";
        synthml_arena_destroy(synthml_arena_get());
        return 1;
    } catch (const std::exception &error) {
        std::cerr << input_name << ":1:1: " << error.what() << "\n";
        synthml_arena_destroy(synthml_arena_get());
        return 1;
    }

    synthml_arena_destroy(synthml_arena_get());

    if (check) {
        std::cerr << "OK: " << input_name << "\n";
        return 0;
    }

    if (!have_output || output_name == "-") {
        std::cout << translated;
        if (!translated.empty() && translated.back() != '\n') std::cout << "\n";
        return 0;
    }

    std::ofstream output(output_name, std::ios::binary);
    if (!output) {
        std::cerr << output_name << ":1:1: cannot write output file\n";
        return 1;
    }
    output << translated;
    if (!output) {
        std::cerr << output_name << ":1:1: cannot write output file\n";
        return 1;
    }
    return 0;
}
