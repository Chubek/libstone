// Native transport for the generated std.Solver library.
#include "SolverBridge.h"
#include "SolverBackend.hpp"

#include <smtlib2/session.hpp>

#include <algorithm>
#include <exception>
#include <iterator>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

std::string run_headstone(std::string_view script) {
    smtlib2::Session session(smtlib2::BoolSolver::default_max_variables, {},
                             smtlib2::LogicMode::require_explicit,
                             smtlib2::SyntaxMode::compatible,
                             smtlib2::FileOutputPolicy::streams_only);
    auto limits = smtlib2::session_reader_limits();
    limits.text_encoding = smtlib2::TextEncoding::utf8;
    std::string replies;
    for (const auto& reply : session.execute(script, limits)) {
        replies += reply.text;
        replies += '\n';
    }
    return replies;
}

bool allowed_option(std::string_view keyword) {
    constexpr std::string_view options[] = {
        ":global-declarations", ":interactive-mode", ":print-success",
        ":produce-assertions", ":produce-assignments", ":produce-models",
        ":produce-proofs", ":produce-unsat-assumptions", ":produce-unsat-cores",
        ":random-seed", ":reproducible-resource-limit", ":verbosity"
    };
    return std::find(std::begin(options), std::end(options), keyword) != std::end(options);
}

bool allowed_metadata(std::string_view keyword) {
    constexpr std::string_view metadata[] = {
        ":category", ":difficulty", ":license", ":notes", ":smt-lib-version",
        ":source", ":status"
    };
    return std::find(std::begin(metadata), std::end(metadata), keyword) != std::end(metadata);
}

void reject_ambiguous_strings(const smtlib2::SExpr& form) {
    // Some solver dialects recognize a backslash before a quote. Never send
    // strings whose boundaries can change when re-read by the child process.
    if (form.kind == smtlib2::TokenKind::string_literal &&
        form.atom.find("\\\"") != std::string::npos)
        throw smtlib2::Error(form.span, "backslash before a string quote is not allowed",
                             smtlib2::ErrorCategory::unsupported);
    for (const auto& child : form.children)
        reject_ambiguous_strings(child);
}

std::string external_script(std::string_view source) {
    smtlib2::Limits limits;
    limits.text_encoding = smtlib2::TextEncoding::utf8;
    const auto parsed = smtlib2::parse_script(source, limits, smtlib2::SyntaxMode::smtlib26);
    for (const auto& command : parsed.commands) {
        using Kind = smtlib2::CommandKind;
        if (command.kind == Kind::set_option || command.kind == Kind::set_info) {
            const auto& attribute = std::get<smtlib2::AttributeSyntax>(command.value);
            const bool allowed = command.kind == Kind::set_option
                ? allowed_option(attribute.keyword) : allowed_metadata(attribute.keyword);
            if (!allowed)
                throw smtlib2::Error(attribute.span, "setting " + attribute.keyword +
                                     " is not allowed for external solvers",
                                     smtlib2::ErrorCategory::unsupported);
        }
        reject_ambiguous_strings(command.syntax);
    }
    return smtlib2::print(parsed);
}

std::string run(std::string_view backend, std::string_view script) {
    if (backend == "headstone") return run_headstone(script);
    if (backend == "z3" || backend == "cvc5")
        return llsynth::solver::run_external(backend, external_script(script));
    throw std::invalid_argument("unknown solver backend");
}

std::string describe_error(std::string_view backend, const smtlib2::Error& error) {
    const auto& position = error.span().begin;
    std::string message = std::string(backend) + ':' + std::to_string(position.line) + ':'
                          + std::to_string(position.column) + ": ";
    if (error.category() == smtlib2::ErrorCategory::unsupported)
        message += "unsupported: ";
    return message + error.what();
}

// LLSynth copies the strings across its native boundary. Keep them alive for
// that copy and for a subsequent error inquiry on the same thread.
thread_local std::string replies;
thread_local std::string diagnostic;
thread_local const char* fallback_error = nullptr;

} // namespace

extern "C" const char* llsynth_solver_run(const char* script, const char* backend) {
    replies.clear();
    diagnostic.clear();
    fallback_error = nullptr;
    if (!script || !backend) {
        fallback_error = "expected an SMT-LIB script and a backend name";
        return "";
    }
    try {
        try {
            replies = run(backend, script);
            return replies.c_str();
        } catch (const smtlib2::Error& error) {
            diagnostic = describe_error(backend, error);
        } catch (const std::exception& error) {
            diagnostic = error.what();
        }
    } catch (...) {
        // Never allow native exceptions to cross the scalar C ABI.
        fallback_error = "solver backend failed";
    }
    return "";
}

extern "C" const char* llsynth_solver_error(void) {
    return fallback_error ? fallback_error : diagnostic.c_str();
}
