// Optional development CLI. Not installed and not part of Headstone::CCAMR.
#include "tool_support.hpp"
#include "native_library.hpp"
#include "ppx_process.hpp"

#include <ccamr/ccamr.hpp>

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;

void usage(std::ostream& out) {
    out << "usage: ccamr [-e EXPR | --file FILE | FILE] [options]\n"
           "  -e, --eval EXPR              evaluate EXPR and print its result\n"
           "      --file FILE              run FILE (no automatic result print)\n"
           "      --lib-path DIRS          colon-separated CCAMR library search dirs\n"
           "                               (overrides the CCAMR_PATH environment variable)\n"
           "      --emit FORMAT            serialize the parsed AST instead of running it\n"
           "                               (sexpr|json|yaml|bson)\n"
           "      --output PATH            write the serialized AST to PATH\n"
           "      --output-mmap PATH       write the serialized AST through a memory map\n"
           "      --semantic               include derived semantic annotations\n"
           "      --spans                  include source spans\n"
           "      --directives             print the chunk's {!...} directives\n"
           "      --ppx EXECUTABLE         rewrite the serialized AST with an external PPX\n"
           "      --ppx-arg VALUE          append one argument to the PPX argv (repeatable)\n"
           "      --check-type             check gradual type annotations\n"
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

// Split a colon-separated search path, dropping empty entries.
std::vector<std::string> split_path(std::string_view text) {
    std::vector<std::string> entries;
    std::size_t begin = 0;
    while (begin <= text.size()) {
        const std::size_t end = text.find(':', begin);
        const std::string_view part =
            text.substr(begin, end == std::string_view::npos ? std::string_view::npos : end - begin);
        if (!part.empty()) entries.emplace_back(part);
        if (end == std::string_view::npos) break;
        begin = end + 1;
    }
    return entries;
}

std::string normalize_dir(const std::string& dir) {
    std::error_code error;
    const std::filesystem::path path(dir);
    const std::filesystem::path absolute = std::filesystem::absolute(path, error);
    return (error ? path : absolute).lexically_normal().string();
}

// Build the per-state host capabilities the CLI opts into. The CLI is a
// development tool, so it enables the read/module facilities a library search
// path needs; process and native-module access stay off unless the matching
// flag is present.
ccamr::StateOptions make_options(const ccamr::Limits& limits,
                                 const std::vector<std::string>& search_dirs,
                                 bool allow_process, bool allow_native) {
    ccamr::StateOptions options;
    options.limits = limits;
    auto& caps = options.capabilities;
    caps.io = true;
    caps.filesystem = true;
    caps.modules = true;
    caps.env = true;
    caps.process = allow_process;
    caps.native_modules = allow_native;
    caps.max_bytes = limits.source_bytes;
    caps.read_roots = search_dirs;
    return options;
}

// A CCAMR library path is a colon-separated list of directories. `--lib-path`
// wins over `CCAMR_PATH`; both are augmented with the current directory and the
// input file's directory so ordinary relative requires keep working.
std::vector<std::string> resolve_search_dirs(const std::string& cli_path,
                                             const std::string& input_file) {
    std::string text = cli_path;
    if (text.empty()) {
        if (const char* env = std::getenv("CCAMR_PATH")) text = env;
    }
    std::vector<std::string> dirs = split_path(text);
    dirs.push_back(".");
    if (!input_file.empty()) {
        std::error_code error;
        const std::filesystem::path parent = std::filesystem::path(input_file).parent_path();
        if (!parent.empty()) dirs.push_back(parent.string());
    }
    std::vector<std::string> normalized;
    for (const std::string& dir : dirs) normalized.push_back(normalize_dir(dir));
    return normalized;
}

std::string join_path(const std::vector<std::string>& dirs) {
    std::string out;
    for (std::size_t i = 0; i < dirs.size(); ++i) {
        if (i != 0) out += ':';
        out += dirs[i];
    }
    return out;
}

bool parse_format(const std::string& name, ccamr::sexpr::Format& out) {
    return ccamr::sexpr::format_from_name(name, out);
}

int emit_directives(const ccamr::Chunk& chunk) {
    for (const ccamr::Directive& directive : chunk.directives) {
        std::cout << "{!" << directive.name;
        if (!directive.target.empty()) std::cout << '#' << directive.target;
        if (directive.value) {
            std::cout << ':' << ccamr::sexpr::detail::lua_quote(*directive.value);
        } else if (!directive.params.empty()) {
            std::cout << ":(";
            for (std::size_t i = 0; i < directive.params.size(); ++i) {
                if (i != 0) std::cout << ", ";
                std::cout << directive.params[i];
            }
            std::cout << ')';
        }
        std::cout << "}\n";
    }
    return kExitOk;
}

}  // namespace

int main(int argc, char** argv) {
    ccamr::Limits limits;
    std::string expression;
    std::string file;
    std::string lib_path;
    std::string emit_format;
    std::string output_path;
    std::string mmap_path;
    std::string ppx_executable;
    std::vector<std::string> ppx_args;
    bool have_expression = false;
    bool have_file = false;
    bool semantic = false;
    bool spans = false;
    bool directives = false;
    bool check_types = false;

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
        if (argument == "--lib-path") {
            if (!take_value(i, argc, argv, lib_path)) return usage_error("missing value for --lib-path");
            continue;
        }
        if (argument == "--emit") {
            if (!take_value(i, argc, argv, emit_format)) return usage_error("missing value for --emit");
            continue;
        }
        if (argument == "--output") {
            if (!take_value(i, argc, argv, output_path)) return usage_error("missing value for --output");
            continue;
        }
        if (argument == "--output-mmap") {
            if (!take_value(i, argc, argv, mmap_path)) return usage_error("missing value for --output-mmap");
            continue;
        }
        if (argument == "--ppx") {
            if (!take_value(i, argc, argv, ppx_executable)) return usage_error("missing value for --ppx");
            continue;
        }
        if (argument == "--ppx-arg") {
            std::string value;
            if (!take_value(i, argc, argv, value)) return usage_error("missing value for --ppx-arg");
            ppx_args.push_back(std::move(value));
            continue;
        }
        if (argument == "--semantic") {
            semantic = true;
            continue;
        }
        if (argument == "--spans") {
            spans = true;
            continue;
        }
        if (argument == "--directives") {
            directives = true;
            continue;
        }
        if (argument == "--check-type") {
            check_types = true;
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

    ccamr::sexpr::Format format = ccamr::sexpr::Format::sexpr;
    if (!emit_format.empty() && !parse_format(emit_format, format))
        return usage_error("unknown --emit format: " + emit_format);
    if (!output_path.empty() && !mmap_path.empty())
        return usage_error("--output and --output-mmap are mutually exclusive");
    const bool serializing = !emit_format.empty() || !output_path.empty() || !mmap_path.empty();

    try {
        std::string source;
        if (have_expression) {
            source = "return " + expression;
        } else {
            std::string error;
            if (!ccamr_tool::read_source_file(file, limits, source, error)) {
                std::cerr << "ccamr: " << file << ": " << error << '\n';
                return kExitError;
            }
        }
        if (directives) {
            const ccamr::Chunk chunk = ccamr::parse(source, limits);
            if (check_types) ccamr::typing::check(chunk, limits);
            return emit_directives(chunk);
        }

        if (serializing) {
            ccamr::sexpr::Options options;
            options.semantic = semantic;
            options.spans = spans;
            options.format = format;
            const ccamr::Chunk chunk = ccamr::parse(source, limits);
            if (check_types) ccamr::typing::check(chunk, limits);
            if (!mmap_path.empty()) {
                // Size the mapping from a pure in-memory render, then write the
                // same bytes through the memory-mapped sink.
                const std::string bytes = ccamr::sexpr::serialize(chunk, options);
                ccamr::sexpr::MmapSink sink(mmap_path, bytes.size());
                sink.write(bytes);
                sink.finish();
            } else if (!output_path.empty()) {
                ccamr::sexpr::FileSink sink(output_path);
                ccamr::sexpr::serialize_to(sink, chunk, options);
                sink.finish();
            } else {
                std::cout << ccamr::sexpr::serialize(chunk, options);
            }
            return kExitOk;
        }

        const std::vector<std::string> search_dirs = resolve_search_dirs(lib_path, file);
        const bool enable_host_options = !lib_path.empty() || !ppx_executable.empty() ||
                                         std::getenv("CCAMR_PATH") != nullptr;
        if (!enable_host_options && !check_types) {
            (void)ccamr::run(source, limits);
            return kExitOk;
        }

        ccamr::StateOptions options;
        if (enable_host_options) {
            options = make_options(limits, search_dirs, !ppx_executable.empty(), !lib_path.empty());
        } else {
            options.limits = limits;
        }
        options.check_types = check_types;
        ccamr_tool::NativeLibraries native_libraries;
        ccamr::State state(std::move(options));
        if (!lib_path.empty() || std::getenv("CCAMR_PATH") != nullptr) {
            const std::string joined = join_path(search_dirs);
            state.register_value("__ccamr.meta.path", ccamr::Value(joined));
            state.register_value(ccamr::stdlib::package::kPathKey, ccamr::Value(joined));
            native_libraries.install(state);
        }
        if (!ppx_executable.empty()) {
            if (!ccamr_tool::install_ppx_process(state))
                return usage_error("the PPX process adapter is unavailable on this platform");
        }

        std::string run_source = source;
        if (!ppx_executable.empty()) {
            ccamr::sexpr::Options serialize_options;
            serialize_options.format = ccamr::sexpr::Format::sexpr;
            const std::string ast =
                ccamr::sexpr::serialize(ccamr::parse(source, limits), serialize_options);
            std::vector<ccamr::Value> call;
            call.emplace_back(ast);
            call.emplace_back(ppx_executable);
            for (const std::string& arg : ppx_args) call.emplace_back(arg);
            const ccamr::stdlib::ppx::ResultList rewritten = ccamr::stdlib::ppx::rewrite(
                state, std::span<const ccamr::Value>(call.data(), call.size()), {});
            if (rewritten.empty() || !rewritten.front().is_string())
                return usage_error("the PPX did not return a serialized AST");
            const ccamr::sexpr::EmitResult emitted =
                ccamr::sexpr::emit_source(*rewritten.front().as_string(), limits);
            if (!emitted.ok) {
                std::cerr << "ccamr: ppx: " << emitted.error << '\n';
                return kExitError;
            }
            run_source = emitted.source;
        }

        (void)ccamr::run(state, run_source);
        return kExitOk;
    } catch (const ccamr::Error& error) {
        std::cerr << ccamr_tool::describe_error(error, have_expression ? "<eval>" : file) << '\n';
        return kExitError;
    } catch (const std::exception& error) {
        std::cerr << "ccamr: " << error.what() << '\n';
        return kExitError;
    }
}
