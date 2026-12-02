// Development-only differential conformance driver.
//
// Not installed and not part of Headstone::CCAMR. It mirrors the parts of the
// standalone Lua command line that the differential corpus observes:
//
//   ccamr_conformance_driver -e EXPR   evaluate EXPR and print all results
//   ccamr_conformance_driver FILE     run FILE (scripts print themselves)
//
// `print` is wired to a host write sink, exactly as an embedder would do. Exit
// codes: 0 success, 1 compile/runtime/limit error, 2 usage error. Diagnostics
// go to stderr; uncaught runtime errors use the Lua command-line traceback.
#include "tool_support.hpp"

#include <ccamr/ccamr.hpp>

#include <cmath>
#include <cstdio>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr int kExitOk = 0;
constexpr int kExitError = 1;
constexpr int kExitUsage = 2;

void write_stdout(const std::string& text) {
    std::fwrite(text.data(), 1, text.size(), stdout);
    std::fflush(stdout);
}

// Lua 5.4 `print` spelling for the covered scalar and string surface.
std::string lua_tostring(const ccamr::Value& value) {
    const auto& storage = value.storage();
    if (std::holds_alternative<std::monostate>(storage)) return "nil";
    if (const auto* b = std::get_if<bool>(&storage)) return *b ? "true" : "false";
    if (const auto* i = std::get_if<std::int64_t>(&storage)) return std::to_string(*i);
    if (const auto* d = std::get_if<double>(&storage)) {
        if (std::isnan(*d)) return "nan";
        if (std::isinf(*d)) return *d < 0 ? "-inf" : "inf";
        char buffer[64];
        const int written = std::snprintf(buffer, sizeof buffer, "%.14g", *d);
        std::string text = written > 0 ? std::string(buffer, static_cast<std::size_t>(written))
                                       : std::string("0.0");
        // Lua's print appends ".0" to a finite float whose %.14g spelling
        // looks like an integer, so `print(1.0)`, `print(-0.0)` and
        // `print(2^53)` are distinguishable from the integer forms.
        if (text.find_first_of(".eEn") == std::string::npos) text += ".0";
        return text;
    }
    if (const auto* s = std::get_if<std::string>(&storage)) return *s;
    // The corpus must not depend on pointer spellings; keep a stable marker.
    return std::string("<") + value.type() + ">";
}

ccamr::Value print_results(ccamr::State&, std::span<const ccamr::Value> args,
                           ccamr::Span) {
    std::string line;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i != 0) line.push_back('\t');
        line += lua_tostring(args[i]);
    }
    line.push_back('\n');
    write_stdout(line);
    return ccamr::Value{};
}

// Development tool: a file-scope sink is acceptable here (the shipped headers
// remain free of global mutable state).
ccamr::Value host_write(ccamr::State& state, std::span<const ccamr::Value> args,
                        ccamr::Span where) {
    if (args.empty() || !std::holds_alternative<std::string>(args.front().storage()))
        return print_results(state, args, where);
    const auto& text = std::get<std::string>(args.front().storage());
    write_stdout(text);
    return ccamr::Value{};
}

int run_chunk(ccamr::State& state, const std::string& source, const std::string& name,
              bool print_result) {
    try {
        const ccamr::Program program =
            ccamr::compile(source, print_result ? "=(command line)" : "@" + name, state.limits());
        ccamr::VM machine(state.limits());
        if (print_result) {
            // The Lua oracle prints the expression while the state is live,
            // before closing it and running its __gc callbacks.
            const auto result = machine.execute_retained(state, program);
            std::cout << lua_tostring(ccamr::vm_detail::retain_execution_result(result.value())) << '\n';
        } else {
            (void)machine.execute(state, program);
        }
        return kExitOk;
    } catch (const ccamr::Error& error) {
        if (error.category() == ccamr::ErrorCategory::runtime && !error.trace().empty()) {
            std::cerr << "lua5.4: " << error.lua_message() << "\nstack traceback:";
            auto line = error.where().begin.line;
            for (const auto& frame : error.trace()) {
                std::cerr << "\n\t" << frame.source_id << ':';
                if (line) std::cerr << line << ':';
                std::cerr << " in " << frame.lua_context;
                line = frame.where.begin.line;
            }
            std::cerr << "\n\t[C]: in ?\n";
        } else {
            std::cerr << ccamr_tool::describe_error(error, name) << '\n';
        }
        return kExitError;
    } catch (const std::exception& error) {
        std::cerr << "ccamr: " << error.what() << '\n';
        return kExitError;
    }
}

}  // namespace

int main(int argc, char** argv) {
    const bool allow_modules = argc > 1 && std::string_view(argv[1]) == "--allow-modules";
    const bool suite = argc > 1 && std::string_view(argv[1]) == "--suite-profile";
    if (allow_modules || suite) {
        --argc;
        ++argv;
    }
    if (argc != 2 && !(argc == 3 && std::string_view(argv[1]) == "-e")) {
        std::cerr << "usage: ccamr_conformance_driver [--allow-modules|--suite-profile] (-e EXPR | FILE)\n";
        return kExitUsage;
    }

    ccamr::Limits limits;
    limits.source_bytes = 1u << 20u;
    limits.tokens = 1u << 20u;
    limits.nesting = 256;
    limits.instructions = suite ? 1u << 27u : 1u << 20u;
    limits.stack = 1u << 16u;
    limits.locals = 1u << 16u;

    const bool eval_mode = argc == 3;
    std::string source;
    std::string name;
    std::string read_error;
    if (eval_mode) {
        const std::string expression = argv[2];
        if (expression.find('\0') != std::string::npos) {
            std::cerr << "<eval>:1:1: expression contains a NUL byte\n";
            return kExitError;
        }
        source = "return " + expression;
        name = "<eval>";
    } else {
        name = argv[1];
        if (!ccamr_tool::read_source_file(name, limits, source, read_error)) {
            std::cerr << name << ": " << read_error << '\n';
            return kExitError;
        }
        ccamr::bytecode_detail::skip_file_header(source);
    }

    ccamr::State state;
    state.set_limits(limits);
    if (suite) {
        auto policy = ccamr::stdlib::HostPolicy::development();
        policy.chunk_stdin = stdin;
        ccamr::stdlib::install_host_policy(state, policy);
        state.set_global("_U", ccamr::Value(true));  // official suite's portable user tests
        state.set_global("_port", ccamr::Value(true));
        state.set_global("_soft", ccamr::Value(true));
    } else if (allow_modules) {
        ccamr::HostCapabilities capabilities;
        capabilities.modules = true;  // In-memory modules only: no read roots or native loader.
        state.set_capabilities(std::move(capabilities));
    }
    ccamr::stdlib::register_library(state);
    state.register_function(ccamr::stdlib::detail::kHostWrite, &host_write);
    return run_chunk(state, source, name, eval_mode);
}
