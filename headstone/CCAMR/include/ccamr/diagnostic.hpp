#pragma once
#include <cstddef>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
namespace ccamr {
struct Position { std::size_t offset = 0, line = 1, column = 1; };
struct Span { Position begin, end; };

/// @implstring Classify diagnostics so callers can distinguish lexical,
/// syntactic, runtime and resource-limit failures without parsing messages.
enum class ErrorCategory { lexical, syntax, runtime, limit, internal };

inline const char* to_string(ErrorCategory category) noexcept {
    switch (category) {
    case ErrorCategory::lexical: return "lexical";
    case ErrorCategory::syntax: return "syntax";
    case ErrorCategory::runtime: return "runtime";
    case ErrorCategory::limit: return "limit";
    case ErrorCategory::internal: return "internal";
    }
    return "internal";
}

/// @implstring One frame of a Lua-style call trace: the identity of the
/// function (for example "string.rep") and the span of the call site.
struct TraceEntry { std::string label; Span where; };

class Error : public std::runtime_error {
public:
    Error(Span where, std::string message)
        : Error(where, std::move(message), ErrorCategory::runtime, std::string()) {}
    Error(Span where, std::string message, ErrorCategory category, std::string source_name = {})
        : std::runtime_error(std::move(message)), where_(where), category_(category), source_(std::move(source_name)) {}
    const Span& where() const noexcept { return where_; }
    ErrorCategory category() const noexcept { return category_; }
    /// Name of the originating source file, empty when unknown.
    const std::string& source_name() const noexcept { return source_; }
    /// Innermost call first, as produced by `add_trace` (additive helper).
    const std::vector<TraceEntry>& trace() const noexcept { return trace_; }
    /// Additive: attach one call-trace frame; returns *this for chaining.
    Error& add_trace(std::string label, Span where) {
        trace_.push_back({std::move(label), where});
        return *this;
    }
    /// Additive: remember the originating file name; returns *this.
    Error& with_source_name(std::string name) {
        source_ = std::move(name);
        return *this;
    }
private:
    Span where_;
    ErrorCategory category_ = ErrorCategory::runtime;
    std::string source_;
    std::vector<TraceEntry> trace_;
};

struct Limits {
    std::size_t source_bytes = 1024 * 1024, tokens = 100000, nesting = 256;
    std::size_t instructions = 100000, stack = 4096, locals = 4096;
    /// Additive (lexer wave): decoded bytes of a single string literal.
    std::size_t string_bytes = 1024 * 1024;
    /// Additive (lexer wave): raw bytes of a single comment, long or short.
    std::size_t comment_bytes = 1024 * 1024;
    /// Additive (lexer wave): maximum number of '=' in a long bracket.
    std::size_t long_bracket_level = 64;
};
/// @implstring Carry file names, categories, labels and call traces. Bound all
/// allocations and preserve exact source spans across parsing and lowering.
}
