#pragma once
#include <algorithm>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
namespace ccamr {
struct Position { std::size_t offset = 0, line = 1, column = 1; };
struct Span { Position begin, end; };

namespace diagnostic_detail {

enum class NameKind : unsigned char { none, local, upvalue, global, field, method, constant, hook, metamethod };

struct Name {
    NameKind kind = NameKind::none;
    std::string text;
};

inline const char* kind_label(NameKind name_kind) {
    constexpr const char* kinds[] = {"", "local", "upvalue", "global", "field", "method", "constant", "hook", "metamethod"};
    const auto kind = static_cast<unsigned>(name_kind);
    return kind < sizeof(kinds) / sizeof(*kinds) ? kinds[kind] : "";
}

inline std::string variable_suffix(const Name& name) {
    const char* kind = kind_label(name.kind);
    if (!*kind) return {};
    return " (" + std::string(kind) + " '" + name.text.c_str() + "')";
}

struct OperandNames {
    Name first;
    Name second;
};

}  // namespace diagnostic_detail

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
struct TraceEntry {
    std::string label;
    Span where;
    std::string source_id{};
    std::string lua_context{};
};

class Error : public std::runtime_error {
public:
    Error(Span where, std::string message)
        : Error(where, std::move(message), ErrorCategory::runtime, std::string()) {}
    Error(Span where, std::string message, ErrorCategory category, std::string source_name = {})
        : std::runtime_error(std::move(message)), where_(where), category_(category), source_(std::move(source_name)) {}
    const Span& where() const noexcept { return where_; }
    /// Lua reports the scanner's current line, which can differ from the
    /// beginning of a multiline token retained in `where()`.
    std::size_t reported_line() const noexcept { return line_ == 0 ? where_.begin.line : line_; }
    Error& with_reported_line(std::size_t line) noexcept { line_ = line; return *this; }
    /// Lua-facing message, including any VM-supplied position prefix.
    const char* lua_message() const noexcept { return lua_message_.empty() ? what() : lua_message_.c_str(); }
    void with_lua_message(std::string message) { lua_message_ = std::move(message); }
    ErrorCategory category() const noexcept { return category_; }
    /// Name of the originating source file, empty when unknown.
    const std::string& source_name() const noexcept { return source_; }
    /// Innermost call first, as produced by `add_trace` (additive helper).
    const std::vector<TraceEntry>& trace() const noexcept { return trace_; }
    /// Additive: attach one call-trace frame; returns *this for chaining.
    Error& add_trace(std::string label, Span where, std::string source_id = {},
                     std::string lua_context = {}) {
        trace_.push_back({std::move(label), where, std::move(source_id), std::move(lua_context)});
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
    std::string lua_message_;
    std::vector<TraceEntry> trace_;
    std::size_t line_ = 0;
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
    /// Maximum distinct short strings whose pointer identity a state retains.
    std::size_t format_string_identities = 1u << 16;
};

namespace diagnostic_detail {
inline std::size_t operand_name_budget(Limits limits) noexcept {
    // Generated names such as _ENV have no corresponding source bytes.
    constexpr std::size_t multiplier = 8;
    return std::min(std::max(limits.source_bytes, limits.tokens),
                    std::numeric_limits<std::size_t>::max() / multiplier) * multiplier;
}
}  // namespace diagnostic_detail

/// @implstring Carry file names, categories, labels and call traces. Bound all
/// allocations and preserve exact source spans across parsing and lowering.
}
