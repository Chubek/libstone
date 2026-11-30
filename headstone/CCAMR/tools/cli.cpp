// Optional development CLI. Not installed and not part of Headstone::CCAMR.
#include "tool_support.hpp"

#include <ccamr/ccamr.hpp>

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;

void usage(std::ostream& out) {
    out << "usage: ccamr [-e EXPR | --file FILE | FILE] [limit options]\n"
           "  -e, --eval EXPR              evaluate EXPR and print its result\n"
           "      --file FILE              run FILE (no automatic result print)\n"
           "      --max-source-bytes N     source byte limit\n"
           "      --max-tokens N           token limit\n"
           "      --max-nesting N          parser/expression nesting limit\n"
           "      --max-instructions N     bytecode instruction limit\n"
           "      --max-stack N            VM stack limit\n"
           "      --max-locals N           local-slot limit\n"
           "  -h, --help                   show this help\n"
           "  -v, --version                show version\n"
           "exit codes: 0 success, 1 compile/runtime error, 2 usage error\n";
}

int usage_error(const std::string& message) {
    std::cerr << "ccamr: " << message << "\n";
    usage(std::cerr);
    return kExitUsage;
}

bool take_value(int& index, int argc, char** argv, std::string& out) {
    if (index + 1 >= argc) return false;
    out = argv[++index];
    return true;
}

bool apply_limit(const std::string& option, const std::string& value, ccamr::Limits& limits,
                 std::string& error) {
    std::size_t parsed = 0;
    if (!ccamr_tool::parse_size(value, parsed)) {
        error = "invalid number for " + option + ": " + value;
        return false;
    }
    if (option == "--max-source-bytes") limits.source_bytes = parsed;
    else if (option == "--max-tokens") limits.tokens = parsed;
    else if (option == "--max-nesting") limits.nesting = parsed;
    else if (option == "--max-instructions") limits.instructions = parsed;
    else if (option == "--max-stack") limits.stack = parsed;
    else if (option == "--max-locals") limits.locals = parsed;
    else {
        error = "internal error: unknown limit " + option;
        return false;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    ccamr::Limits limits;
    std::string expression;
    std::string file;
    bool have_expression = false;
    bool have_file = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "-h" || argument == "--help") {
            usage(std::cout);
            return kExitOk;
        }
        if (argument == "-v" || argument == "--version") {
            std::cout << "ccamr 0.1.0\n";
            return kExitOk;
        }
        if (argument == "-e" || argument == "--eval") {
            if (!take_value(i, argc, argv, expression)) return usage_error("missing expression after -e");
            have_expression = true;
            continue;
        }
        if (argument == "--file") {
            if (!take_value(i, argc, argv, file)) return usage_error("missing path after --file");
            have_file = true;
            continue;
        }
        if (argument.size() > 2 && argument.substr(0, 2) == "--") {
            std::string value;
            if (!take_value(i, argc, argv, value)) return usage_error("missing value for " + std::string(argument));
            std::string error;
            if (!apply_limit(std::string(argument), value, limits, error)) return usage_error(error);
            continue;
        }
        if (!argument.empty() && argument.front() == '-') {
            return usage_error("unknown option: " + std::string(argument));
        }
        if (have_file) return usage_error("more than one input file");
        file = std::string(argument);
        have_file = true;
    }

    if (have_expression == have_file) return usage_error("exactly one of -e EXPR or FILE is required");

    try {
        if (have_expression) {
            // -e takes an expression, so lower it to a one-expression chunk.
            const std::string source = "return " + expression;
            const ccamr::Value result = ccamr::run(source, limits);
            std::cout << ccamr_tool::format_value(result) << '\n';
            return kExitOk;
        }
        std::string source;
        std::string error;
        if (!ccamr_tool::read_source_file(file, limits, source, error)) {
            std::cerr << "ccamr: " << file << ": " << error << '\n';
            return kExitError;
        }
        (void)ccamr::run(source, limits);
        return kExitOk;
    } catch (const ccamr::Error& error) {
        std::cerr << ccamr_tool::describe_error(error, have_expression ? "<eval>" : file) << '\n';
        return kExitError;
    } catch (const std::exception& error) {
        std::cerr << "ccamr: " << error.what() << '\n';
        return kExitError;
    }
}
