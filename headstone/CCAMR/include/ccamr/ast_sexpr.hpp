#pragma once
/// @file ast_sexpr.hpp
/// @implstring Deterministic, multi-format serialization of the Lua 5.4 AST
/// and CCAMR type hints.
///
/// `serialize` turns a parsed chunk (or a block/statement/expression fragment)
/// into a stable document tree and renders it as S-expressions (the canonical
/// form), JSON, YAML (flow style) or BSON (binary). The bytes depend only on
/// the tree, never on source text, addresses or locale, so two compilers
/// produce identical output. `Options::semantic` adds derived annotations
/// (lexical bindings, scopes, effects); `Options::spans` adds source spans;
/// `Chunk::directives` and type hints are serialized in every format and mode.
///
/// `emit_source` reads a serialized document back, validates it against the
/// AST grammar (rejecting malformed or unrepresentable input with a
/// path-qualified diagnostic) and re-emits equivalent Lua source, so a
/// validated document compiles and runs as ordinary Lua. S-expressions, JSON
/// and YAML round-trip through the reader; BSON round-trips through its own
/// binary reader. JSON/YAML/BSON cannot distinguish a bare atom from a quoted
/// string, so a document that has crossed those formats re-emits quoted atoms
/// in S-expression form; the AST interpretation is unchanged.
///
/// Output is sink-agnostic: the core renders into a `Sink`. The header supplies
/// an in-memory `StringSink`, a buffered `FileSink` and a POSIX `MmapSink`
/// (falling back to buffered writes where `mmap` is unavailable). The
/// serialize-to-buffer path is pure; file and mmap helpers are thin host
/// adapters that a Lua-facing library gates through `host_policy.hpp`.
///
/// `symbols_document`/`serialize_symbols` derive a deterministic symbol table
/// (scopes, bindings, globals, labels, gotos, directives) from a chunk for the
/// `meta` library and for tooling.
#include "ast.hpp"
#include "directive.hpp"
#include "parser.hpp"
#include "type_term.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#  define CCAMR_SEXPR_MMAP 1
#  include <fcntl.h>
#  include <sys/mman.h>
#  include <sys/stat.h>
#  include <unistd.h>
#else
#  define CCAMR_SEXPR_MMAP 0
#endif

namespace ccamr::sexpr {

/// Serialized document format. `sexpr` is canonical and most compact; `bson`
/// is binary and is returned as raw bytes in a `std::string`.
enum class Format { sexpr, json, yaml, bson };

inline const char* format_name(Format format) noexcept {
    switch (format) {
    case Format::sexpr: return "sexpr";
    case Format::json: return "json";
    case Format::yaml: return "yaml";
    case Format::bson: return "bson";
    }
    return "sexpr";
}

/// Case-insensitive format lookup. Accepts `sexpr`/`s-expr`/`sexp`/`lisp`,
/// `json`, `yaml`/`yml` and `bson`.
inline bool format_from_name(std::string_view name, Format& out) noexcept {
    std::string lower;
    lower.reserve(name.size());
    for (char c : name) lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (lower == "sexpr" || lower == "s-expr" || lower == "sexp" || lower == "lisp") {
        out = Format::sexpr;
        return true;
    }
    if (lower == "json") { out = Format::json; return true; }
    if (lower == "yaml" || lower == "yml") { out = Format::yaml; return true; }
    if (lower == "bson") { out = Format::bson; return true; }
    return false;
}

/// Serialization options.
struct Options {
    /// Include derived semantic annotations (resolved names/scopes, effects).
    bool semantic = false;
    /// Include source spans on every node.
    bool spans = false;
    /// Output format; `sexpr` unless a `serialize(..., Format)` overload or a
    /// Lua-facing option overrides it.
    Format format = Format::sexpr;
};

/// Outcome of reading + validating a serialized document back into Lua source.
struct EmitResult {
    bool ok = false;      ///< true when the document was valid
    std::string error;    ///< diagnostics when `!ok`
    std::string source;   ///< equivalent Lua source when `ok`
};

// ---------------------------------------------------------------------------
// Output sinks. The core renderer only calls `write`, so the same bytes can go
// to memory, a file or a memory-mapped file.
// ---------------------------------------------------------------------------

class Sink {
public:
    virtual ~Sink() = default;
    virtual void write(std::string_view bytes) = 0;
};

/// In-memory sink; the pure serialize-to-string path uses it.
class StringSink final : public Sink {
public:
    void write(std::string_view bytes) override { data_.append(bytes.data(), bytes.size()); }
    const std::string& str() const noexcept { return data_; }
    std::string take() { return std::move(data_); }
private:
    std::string data_;
};

/// Buffered disk sink. `finish` flushes and closes; the destructor closes an
/// unfinished sink without throwing.
class FileSink final : public Sink {
public:
    explicit FileSink(std::string path) : path_(std::move(path)) {
        file_ = std::fopen(path_.c_str(), "wb");
        if (file_ == nullptr)
            throw std::runtime_error("ast_sexpr: cannot open '" + path_ + "' for writing");
    }
    ~FileSink() override {
        if (file_ != nullptr) std::fclose(file_);
    }
    FileSink(const FileSink&) = delete;
    FileSink& operator=(const FileSink&) = delete;
    void write(std::string_view bytes) override {
        if (bytes.empty()) return;
        if (std::fwrite(bytes.data(), 1, bytes.size(), file_) != bytes.size())
            throw std::runtime_error("ast_sexpr: write failed for '" + path_ + "'");
    }
    void finish() {
        if (file_ == nullptr) return;
        std::FILE* file = file_;
        file_ = nullptr;
        if (std::fflush(file) != 0 || std::fclose(file) != 0)
            throw std::runtime_error("ast_sexpr: close failed for '" + path_ + "'");
    }
private:
    std::string path_;
    std::FILE* file_ = nullptr;
};

/// Memory-mapped disk sink. The file is sized to `capacity` up front, written
/// through the mapping, then truncated to the number of bytes actually
/// written. Where POSIX `mmap` is unavailable the sink buffers and writes the
/// same bytes on `finish`, so callers do not branch on the host.
class MmapSink final : public Sink {
public:
    MmapSink(std::string path, std::size_t capacity)
        : path_(std::move(path)), capacity_(capacity) {
        if (path_.empty()) throw std::runtime_error("ast_sexpr: empty mmap path");
#if CCAMR_SEXPR_MMAP
        fd_ = ::open(path_.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0666);
        if (fd_ < 0) throw std::runtime_error("ast_sexpr: cannot open '" + path_ + "' for writing");
        if (::ftruncate(fd_, static_cast<off_t>(capacity_)) != 0) {
            ::close(fd_);
            fd_ = -1;
            throw std::runtime_error("ast_sexpr: cannot size '" + path_ + "'");
        }
        if (capacity_ != 0) {
            void* mapped = ::mmap(nullptr, capacity_, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
            if (mapped == MAP_FAILED) {
                ::close(fd_);
                fd_ = -1;
                throw std::runtime_error("ast_sexpr: cannot mmap '" + path_ + "'");
            }
            map_ = mapped;
        }
#else
        buffer_.reserve(capacity_);
#endif
    }
    ~MmapSink() override { close_noexcept(); }
    MmapSink(const MmapSink&) = delete;
    MmapSink& operator=(const MmapSink&) = delete;
    void write(std::string_view bytes) override {
        if (bytes.empty()) return;
        if (bytes.size() > capacity_ - written_)
            throw std::runtime_error("ast_sexpr: mmap sink capacity exceeded");
#if CCAMR_SEXPR_MMAP
        if (map_ != nullptr)
            std::memcpy(static_cast<char*>(map_) + written_, bytes.data(), bytes.size());
#else
        buffer_.append(bytes.data(), bytes.size());
#endif
        written_ += bytes.size();
    }
    void finish() {
        if (finished_) return;
        finished_ = true;
#if CCAMR_SEXPR_MMAP
        if (map_ != nullptr) {
            if (::munmap(map_, capacity_) != 0) {
                map_ = nullptr;
                close_fd();
                throw std::runtime_error("ast_sexpr: munmap failed for '" + path_ + "'");
            }
            map_ = nullptr;
        }
        if (fd_ >= 0) {
            if (::ftruncate(fd_, static_cast<off_t>(written_)) != 0) {
                close_fd();
                throw std::runtime_error("ast_sexpr: cannot truncate '" + path_ + "'");
            }
            close_fd();
        }
#else
        std::FILE* file = std::fopen(path_.c_str(), "wb");
        if (file == nullptr)
            throw std::runtime_error("ast_sexpr: cannot open '" + path_ + "' for writing");
        const bool wrote = buffer_.empty() ||
                           std::fwrite(buffer_.data(), 1, buffer_.size(), file) == buffer_.size();
        const bool closed = std::fclose(file) == 0;
        if (!wrote || !closed)
            throw std::runtime_error("ast_sexpr: write failed for '" + path_ + "'");
#endif
    }
private:
#if CCAMR_SEXPR_MMAP
    void close_fd() noexcept {
        if (fd_ >= 0) {
            ::close(fd_);
            fd_ = -1;
        }
    }
    void close_noexcept() noexcept {
        if (map_ != nullptr) {
            ::munmap(map_, capacity_);
            map_ = nullptr;
        }
        close_fd();
    }
    int fd_ = -1;
    void* map_ = nullptr;
#else
    void close_noexcept() noexcept {}
    std::string buffer_;
#endif
    std::string path_;
    std::size_t capacity_ = 0;
    std::size_t written_ = 0;
    bool finished_ = false;
};

// ---------------------------------------------------------------------------
// Document model. A document is a tree of lists and scalars. A scalar carries
// a `quoted` flag so S-expression output can distinguish a bare atom from a
// quoted string; JSON/YAML/BSON encode every scalar as a string.
// ---------------------------------------------------------------------------

namespace detail {

struct Node {
    bool is_list = false;
    bool quoted = false;
    std::string text;
    std::vector<Node> children;

    static Node list() {
        Node node;
        node.is_list = true;
        return node;
    }
    static Node list(std::string tag) {
        Node node;
        node.is_list = true;
        node.children.push_back(atom(std::move(tag)));
        return node;
    }
    static Node atom(std::string value) {
        Node node;
        node.text = std::move(value);
        return node;
    }
    static Node str(std::string value) {
        Node node;
        node.quoted = true;
        node.text = std::move(value);
        return node;
    }
    Node& push(Node child) {
        children.push_back(std::move(child));
        return *this;
    }
};

// --- scalar text helpers ---------------------------------------------------

inline std::string unescape_quoted(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c != '\\') {
            out += c;
            continue;
        }
        if (++i >= text.size())
            throw std::runtime_error("ast_sexpr: trailing backslash in quoted string");
        const char escape = text[i];
        switch (escape) {
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case '\\': out += '\\'; break;
        case '"': out += '"'; break;
        case '\'': out += '\''; break;
        case '/': out += '/'; break;
        case 'x': {
            if (i + 2 >= text.size())
                throw std::runtime_error("ast_sexpr: truncated \\x escape");
            auto hex = [](char h) -> int {
                if (h >= '0' && h <= '9') return h - '0';
                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                return -1;
            };
            const int hi = hex(text[i + 1]);
            const int lo = hex(text[i + 2]);
            if (hi < 0 || lo < 0)
                throw std::runtime_error("ast_sexpr: invalid \\x escape");
            out += static_cast<char>((hi << 4) | lo);
            i += 2;
            break;
        }
        default:
            throw std::runtime_error(std::string("ast_sexpr: unknown escape '\\") + escape + "'");
        }
    }
    return out;
}

inline void json_escape(std::string_view bytes, std::string& out) {
    out += '"';
    for (unsigned char c : bytes) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                char buffer[8];
                std::snprintf(buffer, sizeof buffer, "\\u%04x", static_cast<unsigned>(c));
                out += buffer;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
}

inline void yaml_escape(std::string_view bytes, std::string& out) {
    out += '"';
    for (unsigned char c : bytes) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20 || c == 0x7f) {
                char buffer[8];
                std::snprintf(buffer, sizeof buffer, "\\x%02x", static_cast<unsigned>(c));
                out += buffer;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
}

/// Lua string literal with escapes that Lua 5.4 accepts (`\n`, `\ddd`, ...).
inline std::string lua_quote(std::string_view bytes) {
    std::string out = "\"";
    for (unsigned char c : bytes) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20 || c == 0x7f) {
                char buffer[8];
                std::snprintf(buffer, sizeof buffer, "\\%03u", static_cast<unsigned>(c));
                out += buffer;
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
    return out;
}

inline bool is_identifier(std::string_view text) {
    if (text.empty()) return false;
    const unsigned char first = static_cast<unsigned char>(text.front());
    if (!(std::isalpha(first) || first == '_')) return false;
    for (unsigned char c : text)
        if (!(std::isalnum(c) || c == '_')) return false;
    return true;
}

inline bool is_keyword(std::string_view text) {
    static const char* keywords[] = {
        "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
        "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return",
        "then", "true", "until", "while"};
    for (const char* keyword : keywords)
        if (text == keyword) return true;
    return false;
}

inline bool digits(std::string_view text, std::size_t& pos, int base) {
    const std::size_t start = pos;
    while (pos < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[pos]);
        const bool ok = base == 16 ? std::isxdigit(c) != 0 : std::isdigit(c) != 0;
        if (!ok) break;
        ++pos;
    }
    return pos > start;
}

inline bool valid_integer_literal(std::string_view text) {
    std::size_t pos = 0;
    if (pos < text.size() && text[pos] == '-') ++pos;
    if (pos + 1 < text.size() && text[pos] == '0' && (text[pos + 1] == 'x' || text[pos + 1] == 'X')) {
        pos += 2;
        return digits(text, pos, 16) && pos == text.size();
    }
    return digits(text, pos, 10) && pos == text.size();
}

inline bool valid_float_literal(std::string_view text) {
    std::size_t pos = 0;
    if (pos < text.size() && text[pos] == '-') ++pos;
    bool hex = false;
    if (pos + 1 < text.size() && text[pos] == '0' && (text[pos + 1] == 'x' || text[pos + 1] == 'X')) {
        hex = true;
        pos += 2;
    }
    bool any = digits(text, pos, hex ? 16 : 10);
    if (pos < text.size() && text[pos] == '.') {
        ++pos;
        any = digits(text, pos, hex ? 16 : 10) || any;
    }
    if (!any) return false;
    if (pos < text.size() &&
        (text[pos] == 'e' || text[pos] == 'E' || text[pos] == 'p' || text[pos] == 'P')) {
        if (hex && !(text[pos] == 'p' || text[pos] == 'P')) return false;
        if (!hex && !(text[pos] == 'e' || text[pos] == 'E')) return false;
        ++pos;
        if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
        if (!digits(text, pos, 10)) return false;
    }
    return pos == text.size();
}

}  // namespace detail

// ---------------------------------------------------------------------------
// AST -> document tree. The tree is the single intermediate form: every format
// writer and reader agrees on it, and `emit_source` consumes it.
// ---------------------------------------------------------------------------

namespace detail {

inline Node& push(Node& parent, Node child) {
    parent.children.push_back(std::move(child));
    return parent;
}

/// Scope/binding resolver used only when `Options::semantic` is set. Scope ids
/// are assigned in a deterministic pre-order walk, so the annotations are
/// stable across runs and compilers.
struct SemContext {
    struct Scope {
        std::size_t id = 0;
        std::size_t fn_depth = 0;
        std::vector<std::string> names;
    };
    enum class Kind { local, upvalue, global };

    std::vector<Scope> scopes;
    std::size_t next_id = 1;
    std::size_t fn_depth = 0;

    std::size_t push_scope() {
        Scope scope;
        scope.id = next_id++;
        scope.fn_depth = fn_depth;
        scopes.push_back(std::move(scope));
        return scopes.back().id;
    }
    void pop_scope() { scopes.pop_back(); }
    void declare(std::string_view name) {
        if (!scopes.empty()) scopes.back().names.emplace_back(name);
    }
    Kind resolve(std::string_view name) const {
        for (std::size_t i = scopes.size(); i-- > 0;) {
            for (const std::string& candidate : scopes[i].names) {
                if (candidate != name) continue;
                return scopes[i].fn_depth == fn_depth ? Kind::local : Kind::upvalue;
            }
        }
        return Kind::global;
    }
    std::size_t current() const { return scopes.empty() ? 0 : scopes.back().id; }
};

inline Node span_node(const Span& span) {
    Node node = Node::list("@span");
    push(node, Node::atom(std::to_string(span.begin.offset)));
    push(node, Node::atom(std::to_string(span.end.offset)));
    return node;
}

inline Node ref_node(const char* kind, std::size_t scope) {
    Node ref = Node::list("ref");
    push(ref, Node::atom(kind));
    push(ref, Node::atom(std::to_string(scope)));
    return ref;
}

inline const char* local_attr_name(LocalAttr attr) noexcept {
    switch (attr) {
    case LocalAttr::none: return "none";
    case LocalAttr::const_: return "const";
    case LocalAttr::close: return "close";
    }
    return "none";
}

inline Node expr_doc(const Expr& expr, const Options& options, SemContext* sem);
inline Node stmt_doc(const Stmt& stmt, const Options& options, SemContext* sem);
inline Node block_doc(const Block& block, const Options& options, SemContext* sem,
                      const std::vector<std::string>& predeclared = {});
inline Node block_body_doc(const Block& block, const Options& options, SemContext* sem,
                           const std::vector<std::string>& predeclared);
inline Node function_doc(const Function& fn, const Options& options, SemContext* sem);

inline Node type_doc(const TypeTerm& term, const Options& options) {
    Node node;
    switch (term.kind) {
    case TypeTerm::Kind::name: node = Node::list("type-name"); break;
    case TypeTerm::Kind::union_: node = Node::list("type-union"); break;
    case TypeTerm::Kind::intersection: node = Node::list("type-intersection"); break;
    case TypeTerm::Kind::arrow: node = Node::list("type-arrow"); break;
    }
    if (term.kind == TypeTerm::Kind::name) push(node, Node::atom(term.name));
    for (const TypeTerm& child : term.children) push(node, type_doc(child, options));
    if (options.spans) push(node, span_node(term.span));
    return node;
}

inline Node type_hint_doc(const char* tag, const TypeTerm& term, const Options& options) {
    Node node = Node::list(tag);
    push(node, type_doc(term, options));
    return node;
}

inline Node params_doc(const Function& fn, const Options& options) {
    Node params = Node::list("params");
    if (fn.method) push(params, Node::list("self"));
    for (const Param& param : fn.params) {
        if (!param.type_hint) {
            push(params, Node::atom(param.name));
            continue;
        }
        Node node = Node::list("param");
        push(node, Node::atom(param.name));
        push(node, type_hint_doc("type-hint", *param.type_hint, options));
        if (options.spans) push(node, span_node(param.span));
        push(params, std::move(node));
    }
    if (fn.vararg) push(params, Node::atom("..."));
    return params;
}

inline Node name_doc(const std::string& name, const Span& span, const Options& options,
                     SemContext* sem) {
    Node node = Node::list("name");
    push(node, Node::atom(name));
    if (sem != nullptr) {
        const SemContext::Kind kind = sem->resolve(name);
        const char* text = kind == SemContext::Kind::local     ? "local"
                           : kind == SemContext::Kind::upvalue ? "upvalue"
                                                               : "global";
        Node annotation = Node::list("@sem");
        push(annotation, ref_node(text, sem->current()));
        push(node, std::move(annotation));
    }
    if (options.spans) push(node, span_node(span));
    return node;
}

inline Node decl_doc(const LocalDecl& decl, const Options& options) {
    Node node = Node::list("decl");
    push(node, Node::atom(decl.name));
    push(node, Node::atom(local_attr_name(decl.attr)));
    if (decl.type_hint) push(node, type_hint_doc("type-hint", *decl.type_hint, options));
    if (options.spans) push(node, span_node(decl.span));
    return node;
}

inline Node function_doc(const Function& fn, const Options& options, SemContext* sem) {
    Node node = Node::list("function");
    push(node, params_doc(fn, options));
    std::vector<std::string> declared;
    if (sem != nullptr) {
        ++sem->fn_depth;
        if (fn.method) declared.emplace_back("self");
        for (const Param& param : fn.params) declared.push_back(param.name);
    }
    push(node, block_doc(fn.body, options, sem, declared));
    if (fn.return_type_hint)
        push(node, type_hint_doc("return-type-hint", *fn.return_type_hint, options));
    if (sem != nullptr) --sem->fn_depth;
    return node;
}

inline Node expr_doc(const Expr& expr, const Options& options, SemContext* sem) {
    Node node;
    switch (expr.kind()) {
    case ExprKind::nil:
        node = Node::list("nil");
        break;
    case ExprKind::boolean:
        node = Node::list("boolean");
        push(node, Node::atom(expr.get<BoolLit>()->value ? "true" : "false"));
        break;
    case ExprKind::integer:
        node = Node::list("integer");
        push(node, Node::atom(expr.get<IntLit>()->raw));
        break;
    case ExprKind::floating:
        node = Node::list("float");
        push(node, Node::atom(expr.get<FloatLit>()->raw));
        break;
    case ExprKind::string:
        node = Node::list("string");
        push(node, Node::str(expr.get<StringLit>()->bytes));
        break;
    case ExprKind::name:
        node = name_doc(expr.get<NameExpr>()->name, expr.span, options, sem);
        break;
    case ExprKind::vararg:
        node = Node::list("vararg");
        break;
    case ExprKind::unary: {
        const auto& unary = *expr.get<UnaryExpr>();
        node = Node::list("unop");
        push(node, Node::atom(to_string(unary.op)));
        push(node, expr_doc(*unary.operand, options, sem));
        break;
    }
    case ExprKind::binary: {
        const auto& binary = *expr.get<BinaryExpr>();
        node = Node::list("binop");
        push(node, Node::atom(to_string(binary.op)));
        push(node, expr_doc(*binary.lhs, options, sem));
        push(node, expr_doc(*binary.rhs, options, sem));
        break;
    }
    case ExprKind::index: {
        const auto& index = *expr.get<IndexExpr>();
        if (index.dot) {
            const auto* key = index.key->get<StringLit>();
            node = Node::list("member");
            push(node, expr_doc(*index.object, options, sem));
            push(node, Node::str(key != nullptr ? key->bytes : ast_detail::expr_text(*index.key)));
        } else {
            node = Node::list("index");
            push(node, expr_doc(*index.object, options, sem));
            push(node, expr_doc(*index.key, options, sem));
        }
        break;
    }
    case ExprKind::call: {
        const auto& call = *expr.get<CallExpr>();
        node = Node::list("call");
        push(node, expr_doc(*call.callee, options, sem));
        for (const ExprPtr& arg : call.args) push(node, expr_doc(*arg, options, sem));
        break;
    }
    case ExprKind::method_call: {
        const auto& call = *expr.get<MethodCallExpr>();
        node = Node::list("method");
        push(node, expr_doc(*call.object, options, sem));
        push(node, Node::atom(call.method));
        for (const ExprPtr& arg : call.args) push(node, expr_doc(*arg, options, sem));
        break;
    }
    case ExprKind::function:
        node = function_doc(*expr.get<FunctionExpr>()->function, options, sem);
        break;
    case ExprKind::table: {
        node = Node::list("table");
        for (const TableField& field : expr.get<TableExpr>()->fields) {
            switch (field.kind) {
            case TableFieldKind::array: {
                Node item = Node::list("array");
                push(item, expr_doc(*field.value, options, sem));
                push(node, std::move(item));
                break;
            }
            case TableFieldKind::named: {
                Node item = Node::list("named");
                push(item, Node::atom(field.name));
                push(item, expr_doc(*field.value, options, sem));
                push(node, std::move(item));
                break;
            }
            case TableFieldKind::keyed: {
                Node item = Node::list("keyed");
                push(item, expr_doc(*field.key, options, sem));
                push(item, expr_doc(*field.value, options, sem));
                push(node, std::move(item));
                break;
            }
            }
        }
        break;
    }
    case ExprKind::paren:
        node = Node::list("paren");
        push(node, expr_doc(*expr.get<ParenExpr>()->inner, options, sem));
        break;
    }
    if (options.spans) push(node, span_node(expr.span));
    return node;
}

inline Node stmt_doc(const Stmt& stmt, const Options& options, SemContext* sem) {
    Node node;
    switch (stmt.kind()) {
    case StmtKind::empty:
        node = Node::list("empty");
        break;
    case StmtKind::local: {
        const auto& local = *stmt.get<LocalStmt>();
        node = Node::list("local");
        Node names = Node::list("names");
        for (const LocalDecl& decl : local.names) push(names, decl_doc(decl, options));
        push(node, std::move(names));
        Node values = Node::list("values");
        for (const ExprPtr& value : local.values) push(values, expr_doc(*value, options, sem));
        push(node, std::move(values));
        if (sem != nullptr) {
            for (const LocalDecl& decl : local.names) sem->declare(decl.name);
            Node annotation = Node::list("@sem");
            push(annotation, Node::list("effect"));
            push(annotation.children.back(), Node::atom("write"));
            push(node, std::move(annotation));
        }
        break;
    }
    case StmtKind::assign: {
        const auto& assign = *stmt.get<AssignStmt>();
        node = Node::list("assign");
        Node targets = Node::list("targets");
        for (const ExprPtr& target : assign.targets) push(targets, expr_doc(*target, options, sem));
        push(node, std::move(targets));
        Node values = Node::list("values");
        for (const ExprPtr& value : assign.values) push(values, expr_doc(*value, options, sem));
        push(node, std::move(values));
        if (sem != nullptr) {
            Node annotation = Node::list("@sem");
            push(annotation, Node::list("effect"));
            push(annotation.children.back(), Node::atom("write"));
            push(node, std::move(annotation));
        }
        break;
    }
    case StmtKind::call:
        node = Node::list("call-stmt");
        push(node, expr_doc(*stmt.get<CallStmt>()->call, options, sem));
        if (sem != nullptr) {
            Node annotation = Node::list("@sem");
            push(annotation, Node::list("effect"));
            push(annotation.children.back(), Node::atom("call"));
            push(node, std::move(annotation));
        }
        break;
    case StmtKind::do_:
        node = Node::list("do");
        push(node, block_doc(stmt.get<DoStmt>()->body, options, sem));
        break;
    case StmtKind::while_: {
        const auto& loop = *stmt.get<WhileStmt>();
        node = Node::list("while");
        push(node, expr_doc(*loop.cond, options, sem));
        push(node, block_doc(loop.body, options, sem));
        break;
    }
    case StmtKind::repeat: {
        const auto& loop = *stmt.get<RepeatStmt>();
        node = Node::list("repeat");
        if (sem != nullptr) {
            sem->push_scope();
            push(node, block_doc(loop.body, options, sem));
            push(node, expr_doc(*loop.cond, options, sem));
            sem->pop_scope();
        } else {
            push(node, block_doc(loop.body, options, sem));
            push(node, expr_doc(*loop.cond, options, sem));
        }
        break;
    }
    case StmtKind::if_: {
        const auto& branch = *stmt.get<IfStmt>();
        node = Node::list("if");
        for (const IfClause& clause : branch.clauses) {
            Node item = Node::list("branch");
            push(item, expr_doc(*clause.cond, options, sem));
            push(item, block_doc(clause.body, options, sem));
            push(node, std::move(item));
        }
        if (branch.else_body) {
            Node item = Node::list("else");
            push(item, block_doc(*branch.else_body, options, sem));
            push(node, std::move(item));
        }
        break;
    }
    case StmtKind::numeric_for: {
        const auto& loop = *stmt.get<NumericForStmt>();
        node = Node::list("for-num");
        push(node, Node::atom(loop.var));
        push(node, expr_doc(*loop.init, options, sem));
        push(node, expr_doc(*loop.limit, options, sem));
        if (loop.step) push(node, expr_doc(*loop.step, options, sem));
        if (sem != nullptr) {
            sem->push_scope();
            sem->declare(loop.var);
            push(node, block_doc(loop.body, options, sem));
            sem->pop_scope();
        } else {
            push(node, block_doc(loop.body, options, sem));
        }
        if (loop.type_hint) push(node, type_hint_doc("type-hint", *loop.type_hint, options));
        break;
    }
    case StmtKind::generic_for: {
        const auto& loop = *stmt.get<GenericForStmt>();
        node = Node::list("for-in");
        Node names = Node::list("names");
        for (const LocalDecl& decl : loop.names) push(names, decl_doc(decl, options));
        push(node, std::move(names));
        Node values = Node::list("values");
        for (const ExprPtr& value : loop.values) push(values, expr_doc(*value, options, sem));
        push(node, std::move(values));
        if (sem != nullptr) {
            sem->push_scope();
            for (const LocalDecl& decl : loop.names) sem->declare(decl.name);
            push(node, block_doc(loop.body, options, sem));
            sem->pop_scope();
        } else {
            push(node, block_doc(loop.body, options, sem));
        }
        break;
    }
    case StmtKind::function_decl: {
        const auto& decl = *stmt.get<FunctionDeclStmt>();
        node = Node::list("function-decl");
        Node path = Node::list("path");
        for (const std::string& part : decl.path) push(path, Node::atom(part));
        push(node, std::move(path));
        if (decl.has_method) {
            Node method = Node::list("method");
            push(method, Node::atom(decl.method));
            push(node, std::move(method));
        }
        push(node, function_doc(*decl.function, options, sem));
        if (sem != nullptr) {
            Node annotation = Node::list("@sem");
            push(annotation, Node::list("effect"));
            push(annotation.children.back(), Node::atom("write"));
            push(node, std::move(annotation));
        }
        break;
    }
    case StmtKind::local_function: {
        const auto& decl = *stmt.get<LocalFunctionStmt>();
        node = Node::list("local-function");
        push(node, Node::atom(decl.name));
        if (sem != nullptr) sem->declare(decl.name);
        push(node, function_doc(*decl.function, options, sem));
        if (sem != nullptr) {
            Node annotation = Node::list("@sem");
            push(annotation, Node::list("effect"));
            push(annotation.children.back(), Node::atom("write"));
            push(node, std::move(annotation));
        }
        break;
    }
    case StmtKind::goto_: {
        node = Node::list("goto");
        push(node, Node::atom(stmt.get<GotoStmt>()->label));
        break;
    }
    case StmtKind::label: {
        node = Node::list("label");
        push(node, Node::atom(stmt.get<LabelStmt>()->name));
        break;
    }
    case StmtKind::break_:
        node = Node::list("break");
        break;
    case StmtKind::return_: {
        node = Node::list("return");
        for (const ExprPtr& value : stmt.get<ReturnStmt>()->values)
            push(node, expr_doc(*value, options, sem));
        break;
    }
    }
    if (options.spans) push(node, span_node(stmt.span));
    return node;
}

inline Node block_body_doc(const Block& block, const Options& options, SemContext* sem,
                           const std::vector<std::string>& predeclared) {
    Node node = Node::list("block");
    if (sem != nullptr) {
        for (const std::string& name : predeclared) sem->declare(name);
        Node scope = Node::list("scope");
        push(scope, Node::atom(std::to_string(sem->current())));
        Node annotation = Node::list("@sem");
        push(annotation, std::move(scope));
        if (!predeclared.empty()) {
            Node declares = Node::list("declares");
            for (const std::string& name : predeclared) push(declares, Node::str(name));
            push(annotation, std::move(declares));
        }
        push(node, std::move(annotation));
    }
    for (const StmtPtr& stmt : block.statements) push(node, stmt_doc(*stmt, options, sem));
    if (options.spans) push(node, span_node(block.span));
    return node;
}

inline Node block_doc(const Block& block, const Options& options, SemContext* sem,
                      const std::vector<std::string>& predeclared) {
    if (sem == nullptr) return block_body_doc(block, options, sem, predeclared);
    sem->push_scope();
    Node node = block_body_doc(block, options, sem, predeclared);
    sem->pop_scope();
    return node;
}

inline Node directive_fields(const Directive& directive) {
    Node item = Node::list("directive");
    Node name = Node::list("name");
    push(name, Node::str(directive.name));
    push(item, std::move(name));
    Node target = Node::list("target");
    push(target, Node::str(directive.target));
    push(item, std::move(target));
    Node params = Node::list("params");
    for (const std::string& param : directive.params) push(params, Node::str(param));
    push(item, std::move(params));
    if (directive.value) {
        Node value = Node::list("value");
        push(value, Node::str(*directive.value));
        push(item, std::move(value));
    }
    return item;
}

inline Node directives_doc(const std::vector<Directive>& directives, const Options& options) {
    Node node = Node::list("directives");
    for (const Directive& directive : directives) {
        Node item = directive_fields(directive);
        Node has_statement = Node::list("has_statement");
        push(has_statement, Node::atom(directive.has_statement ? "true" : "false"));
        push(item, std::move(has_statement));
        if (options.spans) push(item, span_node(directive.span));
        if (directive.has_statement) {
            Node statement = Node::list("statement");
            if (options.spans) push(statement, span_node(directive.statement_span));
            push(item, std::move(statement));
        }
        push(node, std::move(item));
    }
    return node;
}

inline Node chunk_doc(const Chunk& chunk, const Options& options) {
    Node node = Node::list("chunk");
    push(node, directives_doc(chunk.directives, options));
    SemContext sem;
    push(node, block_doc(chunk.body, options, options.semantic ? &sem : nullptr));
    if (options.spans) push(node, span_node(chunk.span));
    return node;
}

inline Node block_root_doc(const Block& block, const Options& options) {
    SemContext sem;
    return block_doc(block, options, options.semantic ? &sem : nullptr);
}

inline Node stmt_root_doc(const Stmt& stmt, const Options& options) {
    SemContext sem;
    return stmt_doc(stmt, options, options.semantic ? &sem : nullptr);
}

inline Node expr_root_doc(const Expr& expr, const Options& options) {
    SemContext sem;
    return expr_doc(expr, options, options.semantic ? &sem : nullptr);
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Format writers. Each writer consumes the shared document tree.
// ---------------------------------------------------------------------------

namespace detail {

inline void write_sexpr(const Node& node, std::string& out) {
    if (!node.is_list) {
        if (node.quoted) out += ast_detail::escape_string(node.text);
        else out += node.text;
        return;
    }
    out += '(';
    bool first = true;
    for (const Node& child : node.children) {
        if (!first) out += ' ';
        first = false;
        write_sexpr(child, out);
    }
    out += ')';
}

inline void write_json(const Node& node, std::string& out) {
    if (!node.is_list) {
        if (node.quoted) {
            json_escape(node.text, out);
        } else {
            out += "{\"atom\":";
            json_escape(node.text, out);
            out += '}';
        }
        return;
    }
    out += '[';
    bool first = true;
    for (const Node& child : node.children) {
        if (!first) out += ',';
        first = false;
        if (child.is_list || child.quoted) {
            write_json(child, out);
        } else {
            // The first child is the tag; emit it as a plain JSON string.
            if (&child == &node.children.front()) json_escape(child.text, out);
            else write_json(child, out);
        }
    }
    out += ']';
}

inline bool yaml_plain(std::string_view text) {
    if (text.empty()) return false;
    const unsigned char first = static_cast<unsigned char>(text.front());
    if (!(std::isalpha(first) || first == '_' || first == '@')) return false;
    for (unsigned char c : text)
        if (!(std::isalnum(c) || c == '_' || c == '@' || c == '-' || c == '.')) return false;
    return true;
}

inline void yaml_single(std::string_view text, std::string& out) {
    out += '\'';
    for (char c : text) {
        if (c == '\'') out += "''";
        else out += c;
    }
    out += '\'';
}

inline void write_yaml(const Node& node, std::string& out) {
    if (!node.is_list) {
        if (node.quoted) {
            yaml_escape(node.text, out);
        } else {
            out += "{atom: ";
            yaml_single(node.text, out);
            out += '}';
        }
        return;
    }
    out += '[';
    bool first = true;
    for (const Node& child : node.children) {
        if (!first) out += ", ";
        first = false;
        if (!child.is_list && !child.quoted && &child == &node.children.front()) {
            if (yaml_plain(child.text)) out += child.text;
            else yaml_escape(child.text, out);
        } else {
            write_yaml(child, out);
        }
    }
    out += ']';
}

// --- BSON ------------------------------------------------------------------

inline void bson_i32(std::string& out, std::uint32_t value) {
    out += static_cast<char>(value & 0xff);
    out += static_cast<char>((value >> 8) & 0xff);
    out += static_cast<char>((value >> 16) & 0xff);
    out += static_cast<char>((value >> 24) & 0xff);
}

inline void bson_element_string(std::string& out, std::string_view key, std::string_view value) {
    out += static_cast<char>(0x02);
    out.append(key.data(), key.size());
    out += '\0';
    bson_i32(out, static_cast<std::uint32_t>(value.size() + 1));
    out.append(value.data(), value.size());
    out += '\0';
}

inline void bson_element_doc(std::string& out, std::string_view key, const std::string& doc) {
    out += static_cast<char>(0x03);
    out.append(key.data(), key.size());
    out += '\0';
    out.append(doc.data(), doc.size());
}

inline std::string bson_wrap(std::string body) {
    std::string out;
    bson_i32(out, static_cast<std::uint32_t>(body.size() + 5));
    out += body;
    out += '\0';
    return out;
}

inline std::string bson_atom_doc(std::string_view text) {
    std::string body;
    bson_element_string(body, "a", text);
    return bson_wrap(std::move(body));
}

inline std::string bson_node_doc(const Node& node);

inline std::string bson_list_doc(const Node& node) {
    std::string body;
    bson_element_string(body, "t", node.children.front().text);
    std::string array;
    for (std::size_t i = 1; i < node.children.size(); ++i) {
        const std::string key = std::to_string(i - 1);
        const Node& child = node.children[i];
        if (child.is_list) bson_element_doc(array, key, bson_node_doc(child));
        else if (child.quoted) bson_element_string(array, key, child.text);
        else bson_element_doc(array, key, bson_atom_doc(child.text));
    }
    bson_element_doc(body, "c", bson_wrap(std::move(array)));
    return bson_wrap(std::move(body));
}

inline std::string bson_node_doc(const Node& node) {
    if (node.is_list) return bson_list_doc(node);
    return bson_atom_doc(node.text);
}

inline void write_bson(const Node& node, std::string& out) {
    std::string body;
    bson_element_doc(body, "ast", bson_node_doc(node));
    out += bson_wrap(std::move(body));
}

inline void write_document(const Node& node, Format format, std::string& out) {
    switch (format) {
    case Format::sexpr: write_sexpr(node, out); break;
    case Format::json: write_json(node, out); break;
    case Format::yaml: write_yaml(node, out); break;
    case Format::bson: write_bson(node, out); break;
    }
}

// ---------------------------------------------------------------------------
// Format readers. Each reader validates bounds and returns a document tree.
// ---------------------------------------------------------------------------

inline bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool valid_atom(std::string_view text) {
    if (text.empty()) return false;
    for (char c : text)
        if (is_space(c) || c == '(' || c == ')' || c == '"') return false;
    return true;
}

class SexprReader {
public:
    SexprReader(std::string_view text, const Limits& limits) : text_(text), limits_(limits) {}

    bool parse(Node& out, std::string& error) {
        Node root;
        if (!value(root, error, 0)) return false;
        while (index_ < text_.size() && is_space(text_[index_])) ++index_;
        if (index_ != text_.size()) {
            error = "trailing bytes after the document at offset " + std::to_string(index_);
            return false;
        }
        out = std::move(root);
        return true;
    }

private:
    bool value(Node& out, std::string& error, std::size_t depth) {
        while (index_ < text_.size() && is_space(text_[index_])) ++index_;
        if (index_ >= text_.size()) {
            error = "unexpected end of document";
            return false;
        }
        if (depth > limits_.nesting) {
            error = "nesting limit exceeded";
            return false;
        }
        if (++nodes_ > limits_.tokens) {
            error = "node budget exceeded";
            return false;
        }
        const char c = text_[index_];
        if (c == '(') {
            ++index_;
            Node node = Node::list();
            bool first = true;
            for (;;) {
                while (index_ < text_.size() && is_space(text_[index_])) ++index_;
                if (index_ >= text_.size()) {
                    error = "unterminated list";
                    return false;
                }
                if (text_[index_] == ')') {
                    ++index_;
                    break;
                }
                Node child;
                if (!value(child, error, depth + 1)) return false;
                if (first && (child.is_list || child.quoted)) {
                    error = "list tag must be a bare atom";
                    return false;
                }
                first = false;
                node.children.push_back(std::move(child));
            }
            if (node.children.empty()) {
                error = "empty list";
                return false;
            }
            out = std::move(node);
            return true;
        }
        if (c == ')') {
            error = "unbalanced ')' at offset " + std::to_string(index_);
            return false;
        }
        if (c == '"') {
            std::string bytes;
            if (!quoted(bytes, error)) return false;
            out = Node::str(std::move(bytes));
            return true;
        }
        const std::size_t begin = index_;
        while (index_ < text_.size()) {
            const char ch = text_[index_];
            if (is_space(ch) || ch == '(' || ch == ')' || ch == '"') break;
            ++index_;
        }
        if (index_ == begin) {
            error = "empty atom at offset " + std::to_string(begin);
            return false;
        }
        out = Node::atom(std::string(text_.substr(begin, index_ - begin)));
        return true;
    }

    bool quoted(std::string& out, std::string& error) {
        ++index_;  // opening quote
        while (index_ < text_.size()) {
            const char c = text_[index_++];
            if (c == '"') return true;
            if (c != '\\') {
                if (out.size() >= limits_.string_bytes) {
                    error = "quoted atom exceeds string limit";
                    return false;
                }
                out += c;
                continue;
            }
            if (index_ >= text_.size()) break;
            const char escape = text_[index_++];
            switch (escape) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case '/': out += '/'; break;
            case '\'': out += '\''; break;
            case 'x': {
                if (index_ + 2 > text_.size()) {
                    error = "truncated \\x escape";
                    return false;
                }
                const int high = hex_digit(text_[index_]);
                const int low = hex_digit(text_[index_ + 1]);
                if (high < 0 || low < 0) {
                    error = "invalid \\x escape";
                    return false;
                }
                out += static_cast<char>((high << 4) | low);
                index_ += 2;
                break;
            }
            default:
                error = std::string("unsupported escape '\\") + escape + "'";
                return false;
            }
            if (out.size() > limits_.string_bytes) {
                error = "quoted atom exceeds string limit";
                return false;
            }
        }
        error = "unterminated quoted atom";
        return false;
    }

    static int hex_digit(char c) noexcept {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    std::string_view text_;
    const Limits& limits_;
    std::size_t index_ = 0;
    std::size_t nodes_ = 0;
};

inline bool parse_sexpr(std::string_view text, const Limits& limits, Node& out,
                        std::string& error) {
    SexprReader reader(text, limits);
    return reader.parse(out, error);
}

// --- JSON ------------------------------------------------------------------

class JsonReader {
public:
    JsonReader(std::string_view text, const Limits& limits) : text_(text), limits_(limits) {}

    bool parse(Node& out, std::string& error) {
        if (!value(out, error, 0)) return false;
        skip();
        if (index_ != text_.size()) {
            error = "trailing bytes after the document at offset " + std::to_string(index_);
            return false;
        }
        return true;
    }

private:
    void skip() {
        while (index_ < text_.size() && is_space(text_[index_])) ++index_;
    }

    bool value(Node& out, std::string& error, std::size_t depth) {
        skip();
        if (index_ >= text_.size()) {
            error = "unexpected end of document";
            return false;
        }
        if (depth > limits_.nesting) {
            error = "nesting limit exceeded";
            return false;
        }
        if (++nodes_ > limits_.tokens) {
            error = "node budget exceeded";
            return false;
        }
        const char c = text_[index_];
        if (c == '[') return array(out, error, depth);
        if (c == '{') return object(out, error, depth);
        if (c == '"') {
            std::string bytes;
            if (!string(bytes, error)) return false;
            out = Node::str(std::move(bytes));
            return true;
        }
        error = "expected a JSON array, object or string";
        return false;
    }

    bool array(Node& out, std::string& error, std::size_t depth) {
        ++index_;  // '['
        skip();
        if (index_ >= text_.size() || text_[index_] != '"') {
            error = "JSON array tag must be a string";
            return false;
        }
        std::string tag;
        if (!string(tag, error)) return false;
        if (!valid_atom(tag)) {
            error = "invalid JSON array tag '" + tag + "'";
            return false;
        }
        Node node = Node::list(std::move(tag));
        for (;;) {
            skip();
            if (index_ >= text_.size()) {
                error = "unterminated JSON array";
                return false;
            }
            if (text_[index_] == ']') {
                ++index_;
                break;
            }
            if (text_[index_] != ',') {
                error = "expected ',' in JSON array";
                return false;
            }
            ++index_;
            Node child;
            if (!value(child, error, depth + 1)) return false;
            node.children.push_back(std::move(child));
        }
        out = std::move(node);
        return true;
    }

    bool object(Node& out, std::string& error, std::size_t depth) {
        (void)depth;
        ++index_;  // '{'
        skip();
        if (index_ >= text_.size() || text_[index_] != '"') {
            error = "expected a JSON object key";
            return false;
        }
        std::string key;
        if (!string(key, error)) return false;
        if (key != "atom") {
            error = "unsupported JSON object key '" + key + "'";
            return false;
        }
        skip();
        if (index_ >= text_.size() || text_[index_] != ':') {
            error = "expected ':' in JSON object";
            return false;
        }
        ++index_;
        skip();
        if (index_ >= text_.size() || text_[index_] != '"') {
            error = "JSON atom value must be a string";
            return false;
        }
        std::string bytes;
        if (!string(bytes, error)) return false;
        skip();
        if (index_ >= text_.size() || text_[index_] != '}') {
            error = "expected '}' in JSON object";
            return false;
        }
        ++index_;
        out = Node::atom(std::move(bytes));
        return true;
    }

    bool string(std::string& out, std::string& error) {
        ++index_;  // opening quote
        while (index_ < text_.size()) {
            const char c = text_[index_++];
            if (c == '"') return true;
            if (c != '\\') {
                if (out.size() >= limits_.string_bytes) {
                    error = "JSON string exceeds string limit";
                    return false;
                }
                out += c;
                continue;
            }
            if (index_ >= text_.size()) break;
            const char escape = text_[index_++];
            switch (escape) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                if (index_ + 4 > text_.size()) {
                    error = "truncated \\u escape";
                    return false;
                }
                unsigned code = 0;
                for (int i = 0; i < 4; ++i) {
                    const int digit = hex_digit(text_[index_ + static_cast<std::size_t>(i)]);
                    if (digit < 0) {
                        error = "invalid \\u escape";
                        return false;
                    }
                    code = (code << 4) | static_cast<unsigned>(digit);
                }
                index_ += 4;
                if (code < 0x80) {
                    out += static_cast<char>(code);
                } else if (code < 0x800) {
                    out += static_cast<char>(0xc0 | (code >> 6));
                    out += static_cast<char>(0x80 | (code & 0x3f));
                } else {
                    out += static_cast<char>(0xe0 | (code >> 12));
                    out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
                    out += static_cast<char>(0x80 | (code & 0x3f));
                }
                break;
            }
            default:
                error = std::string("unsupported JSON escape '\\") + escape + "'";
                return false;
            }
            if (out.size() > limits_.string_bytes) {
                error = "JSON string exceeds string limit";
                return false;
            }
        }
        error = "unterminated JSON string";
        return false;
    }

    static int hex_digit(char c) noexcept {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    std::string_view text_;
    const Limits& limits_;
    std::size_t index_ = 0;
    std::size_t nodes_ = 0;
};

inline bool parse_json(std::string_view text, const Limits& limits, Node& out,
                       std::string& error) {
    JsonReader reader(text, limits);
    return reader.parse(out, error);
}

// --- YAML (flow style) ------------------------------------------------------

class YamlReader {
public:
    YamlReader(std::string_view text, const Limits& limits) : text_(text), limits_(limits) {}

    bool parse(Node& out, std::string& error) {
        if (!value(out, error, 0)) return false;
        skip();
        if (index_ != text_.size()) {
            error = "trailing bytes after the document at offset " + std::to_string(index_);
            return false;
        }
        return true;
    }

private:
    void skip() {
        while (index_ < text_.size() && is_space(text_[index_])) ++index_;
    }

    bool value(Node& out, std::string& error, std::size_t depth) {
        skip();
        if (index_ >= text_.size()) {
            error = "unexpected end of document";
            return false;
        }
        if (depth > limits_.nesting) {
            error = "nesting limit exceeded";
            return false;
        }
        if (++nodes_ > limits_.tokens) {
            error = "node budget exceeded";
            return false;
        }
        const char c = text_[index_];
        if (c == '[') return list(out, error, depth);
        if (c == '{') return atom(out, error);
        if (c == '"') {
            std::string bytes;
            if (!double_quoted(bytes, error)) return false;
            out = Node::str(std::move(bytes));
            return true;
        }
        error = "expected a YAML flow list, atom or string";
        return false;
    }

    bool list(Node& out, std::string& error, std::size_t depth) {
        ++index_;  // '['
        Node node = Node::list();
        skip();
        std::string tag;
        if (index_ >= text_.size()) {
            error = "unterminated YAML list";
            return false;
        }
        if (text_[index_] == '"') {
            if (!double_quoted(tag, error)) return false;
        } else {
            const std::size_t begin = index_;
            while (index_ < text_.size()) {
                const char ch = text_[index_];
                if (is_space(ch) || ch == ',' || ch == ']') break;
                ++index_;
            }
            if (index_ == begin) {
                error = "empty YAML list tag";
                return false;
            }
            tag.assign(text_.substr(begin, index_ - begin));
        }
        if (!valid_atom(tag)) {
            error = "invalid YAML list tag '" + tag + "'";
            return false;
        }
        node.children.push_back(Node::atom(tag));
        for (;;) {
            skip();
            if (index_ >= text_.size()) {
                error = "unterminated YAML list";
                return false;
            }
            if (text_[index_] == ']') {
                ++index_;
                break;
            }
            if (text_[index_] != ',') {
                error = "expected ',' in YAML list";
                return false;
            }
            ++index_;
            Node child;
            if (!value(child, error, depth + 1)) return false;
            node.children.push_back(std::move(child));
        }
        out = std::move(node);
        return true;
    }

    bool atom(Node& out, std::string& error) {
        ++index_;  // '{'
        skip();
        const std::size_t begin = index_;
        while (index_ < text_.size() && (std::isalnum(static_cast<unsigned char>(text_[index_])) ||
                                         text_[index_] == '_'))
            ++index_;
        const std::string key(text_.substr(begin, index_ - begin));
        if (key != "atom") {
            error = "unsupported YAML mapping key '" + key + "'";
            return false;
        }
        skip();
        if (index_ >= text_.size() || text_[index_] != ':') {
            error = "expected ':' in YAML atom";
            return false;
        }
        ++index_;
        skip();
        if (index_ >= text_.size() || text_[index_] != '\'') {
            error = "YAML atom value must be single-quoted";
            return false;
        }
        std::string bytes;
        if (!single_quoted(bytes, error)) return false;
        skip();
        if (index_ >= text_.size() || text_[index_] != '}') {
            error = "expected '}' in YAML atom";
            return false;
        }
        ++index_;
        out = Node::atom(std::move(bytes));
        return true;
    }

    bool single_quoted(std::string& out, std::string& error) {
        ++index_;  // opening quote
        while (index_ < text_.size()) {
            const char c = text_[index_++];
            if (c == '\'') {
                if (index_ < text_.size() && text_[index_] == '\'') {
                    ++index_;
                    out += '\'';
                    continue;
                }
                return true;
            }
            if (out.size() >= limits_.string_bytes) {
                error = "YAML atom exceeds string limit";
                return false;
            }
            out += c;
        }
        error = "unterminated YAML atom";
        return false;
    }

    bool double_quoted(std::string& out, std::string& error) {
        ++index_;  // opening quote
        while (index_ < text_.size()) {
            const char c = text_[index_++];
            if (c == '"') return true;
            if (c != '\\') {
                if (out.size() >= limits_.string_bytes) {
                    error = "YAML string exceeds string limit";
                    return false;
                }
                out += c;
                continue;
            }
            if (index_ >= text_.size()) break;
            const char escape = text_[index_++];
            switch (escape) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'x': {
                if (index_ + 2 > text_.size()) {
                    error = "truncated \\x escape";
                    return false;
                }
                const int high = hex_digit(text_[index_]);
                const int low = hex_digit(text_[index_ + 1]);
                if (high < 0 || low < 0) {
                    error = "invalid \\x escape";
                    return false;
                }
                out += static_cast<char>((high << 4) | low);
                index_ += 2;
                break;
            }
            default:
                error = std::string("unsupported YAML escape '\\") + escape + "'";
                return false;
            }
            if (out.size() > limits_.string_bytes) {
                error = "YAML string exceeds string limit";
                return false;
            }
        }
        error = "unterminated YAML string";
        return false;
    }

    static int hex_digit(char c) noexcept {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    std::string_view text_;
    const Limits& limits_;
    std::size_t index_ = 0;
    std::size_t nodes_ = 0;
};

inline bool parse_yaml(std::string_view text, const Limits& limits, Node& out,
                       std::string& error) {
    YamlReader reader(text, limits);
    return reader.parse(out, error);
}

// --- BSON ------------------------------------------------------------------

inline std::uint32_t bson_read_i32(std::string_view bytes, std::size_t pos) {
    return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[pos])) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[pos + 1])) << 8) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[pos + 2])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[pos + 3])) << 24);
}

inline bool bson_read_cstring(std::string_view bytes, std::size_t& pos, std::size_t end,
                              std::string& out) {
    const std::size_t begin = pos;
    while (pos < end && bytes[pos] != '\0') ++pos;
    if (pos >= end) return false;
    out.assign(bytes.substr(begin, pos - begin));
    ++pos;
    return true;
}

struct BsonElement {
    char type = 0;
    std::string key;
    std::string_view value;
};

inline bool bson_parse_document(std::string_view bytes, std::size_t begin, std::size_t end,
                                std::vector<BsonElement>& out, std::string& error) {
    if (end - begin < 5) {
        error = "truncated BSON document";
        return false;
    }
    const std::uint32_t length = bson_read_i32(bytes, begin);
    if (length < 5 || begin + length > end) {
        error = "invalid BSON document length";
        return false;
    }
    const std::size_t stop = begin + length - 1;
    std::size_t pos = begin + 4;
    while (pos < stop) {
        BsonElement element;
        element.type = bytes[pos++];
        if (!bson_read_cstring(bytes, pos, stop, element.key)) {
            error = "truncated BSON element key";
            return false;
        }
        if (element.type == 0x02) {
            if (pos + 4 > stop) {
                error = "truncated BSON string";
                return false;
            }
            const std::uint32_t size = bson_read_i32(bytes, pos);
            pos += 4;
            if (size == 0 || pos + size > stop) {
                error = "invalid BSON string length";
                return false;
            }
            element.value = bytes.substr(pos, size - 1);
            pos += size;
        } else if (element.type == 0x03) {
            if (pos + 4 > stop) {
                error = "truncated BSON document";
                return false;
            }
            const std::uint32_t size = bson_read_i32(bytes, pos);
            if (size < 5 || pos + size > stop) {
                error = "invalid BSON document length";
                return false;
            }
            element.value = bytes.substr(pos, size);
            pos += size;
        } else {
            error = "unsupported BSON element type";
            return false;
        }
        out.push_back(std::move(element));
    }
    if (pos != stop || bytes[stop] != '\0') {
        error = "malformed BSON document";
        return false;
    }
    return true;
}

inline bool bson_node(std::string_view bytes, const Limits& limits, Node& out,
                      std::string& error, std::size_t depth) {
    if (depth > limits.nesting) {
        error = "nesting limit exceeded";
        return false;
    }
    std::vector<BsonElement> elements;
    if (!bson_parse_document(bytes, 0, bytes.size(), elements, error)) return false;
    const BsonElement* tag = nullptr;
    const BsonElement* children = nullptr;
    const BsonElement* atom = nullptr;
    for (const BsonElement& element : elements) {
        if (element.key == "t") tag = &element;
        else if (element.key == "c") children = &element;
        else if (element.key == "a") atom = &element;
    }
    if (atom != nullptr) {
        if (atom->type != 0x02) {
            error = "BSON atom value must be a string";
            return false;
        }
        out = Node::atom(std::string(atom->value));
        return true;
    }
    if (tag == nullptr || children == nullptr) {
        error = "BSON node needs 't' and 'c' fields";
        return false;
    }
    if (tag->type != 0x02 || children->type != 0x03) {
        error = "BSON node fields have wrong types";
        return false;
    }
    Node node = Node::list(std::string(tag->value));
    std::vector<BsonElement> items;
    if (!bson_parse_document(children->value, 0, children->value.size(), items, error))
        return false;
    for (const BsonElement& item : items) {
        Node child;
        if (item.type == 0x02) {
            child = Node::str(std::string(item.value));
        } else if (item.type == 0x03) {
            if (!bson_node(item.value, limits, child, error, depth + 1)) return false;
        } else {
            error = "unsupported BSON child type";
            return false;
        }
        node.children.push_back(std::move(child));
    }
    out = std::move(node);
    return true;
}

inline bool parse_bson(std::string_view bytes, const Limits& limits, Node& out,
                       std::string& error) {
    std::vector<BsonElement> elements;
    if (!bson_parse_document(bytes, 0, bytes.size(), elements, error)) return false;
    for (const BsonElement& element : elements) {
        if (element.key != "ast") continue;
        if (element.type != 0x03) {
            error = "BSON root 'ast' must be a document";
            return false;
        }
        return bson_node(element.value, limits, out, error, 0);
    }
    error = "BSON root is missing the 'ast' field";
    return false;
}

inline bool read_document(std::string_view text, Format format, const Limits& limits, Node& out,
                          std::string& error) {
    switch (format) {
    case Format::sexpr: return parse_sexpr(text, limits, out, error);
    case Format::json: return parse_json(text, limits, out, error);
    case Format::yaml: return parse_yaml(text, limits, out, error);
    case Format::bson: return parse_bson(text, limits, out, error);
    }
    error = "unknown format";
    return false;
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Source emission. Reads a validated document tree and re-emits Lua source.
// `@sem`/`@span` annotations are metadata and are skipped. Precedence-aware
// parenthesization keeps a re-parsed tree structurally equivalent.
// ---------------------------------------------------------------------------

namespace detail {

inline const std::string& list_tag(const Node& node) {
    static const std::string empty;
    if (node.is_list && !node.children.empty() && !node.children.front().is_list)
        return node.children.front().text;
    return empty;
}

inline bool is_annotation(const Node& node) {
    if (!node.is_list || node.children.empty()) return false;
    const std::string& tag = node.children.front().text;
    return tag == "@sem" || tag == "@span";
}

/// Meaningful children of a list node: everything after the tag, excluding
/// semantic/span annotations.
inline void payload(const Node& node, std::vector<const Node*>& out) {
    if (!node.is_list || node.children.empty()) return;
    for (std::size_t i = 1; i < node.children.size(); ++i) {
        const Node& child = node.children[i];
        if (is_annotation(child)) continue;
        out.push_back(&child);
    }
}

/// Left binding power of a binary operator spelling, matching `parser.hpp`.
inline int binop_left_priority(std::string_view op) {
    if (op == "->") return 0;
    if (op == "or") return 1;
    if (op == "and") return 2;
    if (op == "<" || op == ">" || op == "<=" || op == ">=" || op == "~=" || op == "==") return 3;
    if (op == "|") return 4;
    if (op == "~") return 5;
    if (op == "&") return 6;
    if (op == "<<" || op == ">>") return 7;
    if (op == "..") return 9;
    if (op == "+" || op == "-") return 10;
    if (op == "*" || op == "/" || op == "//" || op == "%") return 11;
    if (op == "^") return 14;
    return -1;
}

inline int binop_right_priority(std::string_view op) {
    if (op == "->") return -1;
    if (op == "..") return 8;
    if (op == "^") return 13;
    return binop_left_priority(op);
}

inline constexpr int kUnaryPriority = 12;

inline bool is_prefix_tag(std::string_view tag) {
    return tag == "name" || tag == "index" || tag == "member" || tag == "call" ||
           tag == "method" || tag == "paren";
}

inline int node_priority(const Node& node) {
    const std::string tag = list_tag(node);
    if (tag == "unop") return kUnaryPriority;
    if (tag == "binop") {
        std::vector<const Node*> parts;
        payload(node, parts);
        if (!parts.empty()) return binop_left_priority(parts[0]->text);
    }
    return 100;
}

/// One-shot Lua source emitter over a document tree. Any failure sets `error`
/// and `ok = false`; the caller decides whether to raise or return a diagnostic.
struct SourceEmitter {
    std::string out;
    std::string error;
    std::size_t budget = 0;
    std::size_t depth_ = 0;

    bool fail(std::string message) {
        if (error.empty()) error = std::move(message);
        return false;
    }

    static std::string indent(std::size_t depth) { return std::string(depth * 2, ' '); }

    bool atom_of(const Node& node, std::string& text, const char* what) {
        if (node.is_list) return fail(std::string(what) + " must be an atom");
        text = node.text;
        return true;
    }

    bool tag_of(const Node& node, std::string& tag, const char* what) {
        if (!node.is_list || node.children.empty())
            return fail(std::string(what) + " must be a list node");
        if (node.children.front().is_list)
            return fail(std::string(what) + " has a non-atom tag");
        tag = node.children.front().text;
        return true;
    }

    bool valid_name(const std::string& name, const char* what) {
        if (!is_identifier(name))
            return fail(std::string(what) + " '" + name + "' is not an identifier");
        if (is_keyword(name))
            return fail(std::string(what) + " '" + name + "' is a reserved word");
        return true;
    }

    bool expression(const Node& node, std::string& out);

    bool operand(const Node& node, int parent_priority, bool left_side, bool right_assoc,
                 std::string& out) {
        const std::string tag = list_tag(node);
        int priority = 100;
        if (tag == "binop") {
            std::vector<const Node*> parts;
            payload(node, parts);
            if (parts.size() != 3) return fail("binop needs an operator and two operands");
            priority = binop_left_priority(parts[0]->text);
            if (priority < 0) return fail("unknown binary operator '" + parts[0]->text + "'");
        } else if (tag == "unop") {
            priority = kUnaryPriority;
        }
        std::string text;
        if (!expression(node, text)) return false;
        const bool paren =
            priority < parent_priority ||
            (priority == parent_priority && (right_assoc ? left_side : !left_side));
        if (paren) {
            out += '(';
            out += text;
            out += ')';
        } else {
            out += text;
        }
        return true;
    }

    bool prefix(const Node& node, std::string& out) {
        if (is_prefix_tag(list_tag(node))) return expression(node, out);
        std::string text;
        if (!expression(node, text)) return false;
        out += '(';
        out += text;
        out += ')';
        return true;
    }

    bool expression_list(const std::vector<const Node*>& parts, std::size_t begin, std::string& out) {
        for (std::size_t i = begin; i < parts.size(); ++i) {
            if (i != begin) out += ", ";
            if (!expression(*parts[i], out)) return false;
        }
        return true;
    }

    bool type_term(const Node& node, int minimum_priority, std::string& out) {
        std::string tag;
        if (!tag_of(node, tag, "type term")) return false;
        std::vector<const Node*> parts;
        payload(node, parts);
        if (tag == "type-name") {
            if (parts.size() != 1 || parts[0]->is_list || !ccamr::is_type_name(parts[0]->text))
                return fail("type-name needs one valid type name");
            out += parts[0]->text;
            return true;
        }
        int priority = 0;
        std::string_view op;
        if (tag == "type-arrow") {
            priority = 1;
            op = " -> ";
        } else if (tag == "type-union") {
            priority = 2;
            op = " | ";
        } else if (tag == "type-intersection") {
            priority = 3;
            op = " & ";
        } else {
            return fail("unknown type term '" + tag + "'");
        }
        if (parts.size() != 2) return fail(tag + " needs exactly two type terms");
        // A child at the same precedence needs grouping on the side opposite
        // the operator's associativity.
        const bool right_assoc = tag == "type-arrow";
        const int left_minimum = right_assoc ? priority + 1 : priority;
        const int right_minimum = right_assoc ? priority : priority + 1;
        const bool paren = priority < minimum_priority;
        if (paren) out += '(';
        if (!type_term(*parts[0], left_minimum, out)) return false;
        out += op;
        if (!type_term(*parts[1], right_minimum, out)) return false;
        if (paren) out += ')';
        return true;
    }

    bool type_hint(const Node& node, std::string_view expected_tag, std::string& out) {
        std::vector<const Node*> parts;
        payload(node, parts);
        if (list_tag(node) != expected_tag || parts.size() != 1)
            return fail("expected (" + std::string(expected_tag) + " TYPE)");
        out += ": ";
        return type_term(*parts[0], 0, out);
    }

    bool declaration(const Node& node, bool local) {
        std::vector<const Node*> parts;
        payload(node, parts);
        if (list_tag(node) != "decl" || parts.size() < 2 || parts.size() > 3 ||
            parts[0]->is_list || parts[1]->is_list)
            return fail("declaration needs a name, an attribute and an optional type hint");
        if (!valid_name(parts[0]->text, local ? "local name" : "generic for variable"))
            return false;
        out += parts[0]->text;
        if (parts.size() == 3 && !type_hint(*parts[2], "type-hint", out)) return false;
        const std::string& attr = parts[1]->text;
        if (attr == "none") return true;
        if (!local) return fail("generic for variable cannot have an attribute");
        if (attr != "const" && attr != "close") return fail("unknown local attribute '" + attr + "'");
        out += " <" + attr + '>';
        return true;
    }

    bool params(const Node& node, bool method, std::string& out) {
        std::vector<const Node*> parts;
        payload(node, parts);
        out += '(';
        bool first = true;
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const Node* part = parts[i];
            // The marker is already represented by ':' in a method declaration.
            if (method && i == 0 && list_tag(*part) == "self") {
                std::vector<const Node*> marker;
                payload(*part, marker);
                if (!marker.empty()) return fail("self parameter marker takes no operands");
                continue;
            }
            if (!first) out += ", ";
            first = false;
            if (part->is_list) {
                std::vector<const Node*> parameter;
                payload(*part, parameter);
                if (list_tag(*part) != "param" || parameter.size() != 2 || parameter[0]->is_list)
                    return fail("typed parameter needs a name and a type hint");
                if (!valid_name(parameter[0]->text, "parameter")) return false;
                out += parameter[0]->text;
                if (!type_hint(*parameter[1], "type-hint", out)) return false;
                continue;
            }
            if (part->text == "...") {
                if (i + 1 != parts.size()) return fail("vararg must be the last parameter");
                out += "...";
                continue;
            }
            if (!valid_name(part->text, "parameter")) return false;
            out += part->text;
        }
        out += ')';
        return true;
    }

    bool function_body(const Node& node, bool method = false) {
        std::vector<const Node*> parts;
        payload(node, parts);
        if (parts.size() < 2 || parts.size() > 3)
            return fail("function needs a parameter list, a body and an optional return type hint");
        if (list_tag(*parts[0]) != "params") return fail("function is missing its parameter list");
        std::string text;
        if (!params(*parts[0], method, text)) return false;
        out += text;
        if (list_tag(*parts[1]) != "block") return fail("function body must be a block");
        if (parts.size() == 3 && !type_hint(*parts[2], "return-type-hint", out)) return false;
        const std::size_t saved_depth = depth_;
        const bool ok = block(*parts[1], saved_depth + 1);
        depth_ = saved_depth;
        return ok;
    }


    bool block(const Node& node, std::size_t depth);

    bool statement(const Node& node, std::size_t depth);
};

inline bool SourceEmitter::expression(const Node& node, std::string& out) {
        if (++budget > (1u << 22)) return fail("expression budget exceeded");
        std::string tag;
        if (!tag_of(node, tag, "expression")) return false;
        std::vector<const Node*> parts;
        payload(node, parts);

        if (tag == "nil") { out += "nil"; return true; }
        if (tag == "vararg") { out += "..."; return true; }
        if (tag == "boolean") {
            if (parts.size() != 1) return fail("boolean needs one atom");
            if (parts[0]->text != "true" && parts[0]->text != "false")
                return fail("boolean must be 'true' or 'false'");
            out += parts[0]->text;
            return true;
        }
        if (tag == "integer") {
            if (parts.size() != 1) return fail("integer needs one atom");
            if (!valid_integer_literal(parts[0]->text))
                return fail("invalid integer literal '" + parts[0]->text + "'");
            out += parts[0]->text;
            return true;
        }
        if (tag == "float") {
            if (parts.size() != 1) return fail("float needs one atom");
            std::string text = parts[0]->text;
            if (!valid_float_literal(text))
                return fail("invalid float literal '" + text + "'");
            if (text.find_first_of(".eEpP") == std::string::npos) text += ".0";
            out += text;
            return true;
        }
        if (tag == "string") {
            if (parts.size() != 1 || !parts[0]->quoted)
                return fail("string needs one quoted node");
            out += lua_quote(parts[0]->text);
            return true;
        }
        if (tag == "name") {
            if (parts.size() != 1) return fail("name needs one atom");
            if (!valid_name(parts[0]->text, "name")) return false;
            out += parts[0]->text;
            return true;
        }
        if (tag == "unop") {
            if (parts.size() != 2) return fail("unop needs an operator and an operand");
            const std::string& op = parts[0]->text;
            if (op != "not" && op != "#" && op != "-" && op != "~")
                return fail("unknown unary operator '" + op + "'");
            out += op;
            out += ' ';
            const int child_priority = node_priority(*parts[1]);
            std::string inner;
            if (!expression(*parts[1], inner)) return false;
            if (child_priority < kUnaryPriority) {
                out += '(';
                out += inner;
                out += ')';
            } else {
                out += inner;
            }
            return true;
        }
        if (tag == "binop") {
            if (parts.size() != 3) return fail("binop needs an operator and two operands");
            const std::string& op = parts[0]->text;
            const int left = binop_left_priority(op);
            const int right = binop_right_priority(op);
            if (left < 0) return fail("unknown binary operator '" + op + "'");
            const bool right_assoc = right < left;
            if (!operand(*parts[1], left, true, right_assoc, out)) return false;
            out += ' ';
            out += op;
            out += ' ';
            if (!operand(*parts[2], left, false, right_assoc, out)) return false;
            return true;
        }
        if (tag == "paren") {
            if (parts.size() != 1) return fail("paren needs one operand");
            out += '(';
            if (!expression(*parts[0], out)) return false;
            out += ')';
            return true;
        }
        if (tag == "index") {
            if (parts.size() != 2) return fail("index needs an object and a key");
            if (!prefix(*parts[0], out)) return false;
            out += '[';
            if (!expression(*parts[1], out)) return false;
            out += ']';
            return true;
        }
        if (tag == "member") {
            if (parts.size() != 2) return fail("member needs an object and a field");
            if (!prefix(*parts[0], out)) return false;
            out += '.';
            if (parts[1]->quoted) {
                if (!valid_name(parts[1]->text, "member field")) return false;
                out += parts[1]->text;
            } else {
                out += parts[1]->text;
            }
            return true;
        }
        if (tag == "call") {
            if (parts.size() < 1) return fail("call needs a callee");
            if (!prefix(*parts[0], out)) return false;
            out += '(';
            if (!expression_list(parts, 1, out)) return false;
            out += ')';
            return true;
        }
        if (tag == "method") {
            if (parts.size() < 2) return fail("method call needs an object and a name");
            if (!prefix(*parts[0], out)) return false;
            out += ':';
            if (parts[1]->is_list) return fail("method name must be an atom");
            if (!valid_name(parts[1]->text, "method name")) return false;
            out += parts[1]->text;
            out += '(';
            if (!expression_list(parts, 2, out)) return false;
            out += ')';
            return true;
        }
        if (tag == "function") {
            // Operands can render into a temporary buffer before parenthesizing.
            const bool detached = &out != &this->out;
            if (detached) out.swap(this->out);
            this->out += "function";
            const bool ok = function_body(node);
            if (ok) this->out += "end";
            if (detached) out.swap(this->out);
            return ok;
        }
        if (tag == "table") {
            out += '{';
            bool first = true;
            for (const Node* field : parts) {
                std::string field_tag;
                if (!tag_of(*field, field_tag, "table field")) return false;
                std::vector<const Node*> field_parts;
                payload(*field, field_parts);
                if (!first) out += ", ";
                first = false;
                if (field_tag == "array") {
                    if (field_parts.size() != 1) return fail("array field needs one value");
                    if (!expression(*field_parts[0], out)) return false;
                } else if (field_tag == "named") {
                    if (field_parts.size() != 2) return fail("named field needs a name and a value");
                    if (!valid_name(field_parts[0]->text, "field name")) return false;
                    out += field_parts[0]->text;
                    out += " = ";
                    if (!expression(*field_parts[1], out)) return false;
                } else if (field_tag == "keyed") {
                    if (field_parts.size() != 2) return fail("keyed field needs a key and a value");
                    out += '[';
                    if (!expression(*field_parts[0], out)) return false;
                    out += "] = ";
                    if (!expression(*field_parts[1], out)) return false;
                } else {
                    return fail("unknown table field '" + field_tag + "'");
                }
            }
            out += '}';
            return true;
        }
        return fail("unknown expression tag '" + tag + "'");
    }

inline bool SourceEmitter::block(const Node& node, std::size_t inner_depth) {
    std::vector<const Node*> parts;
    payload(node, parts);
    bool previous_terminated = false;
    for (const Node* stmt : parts) {
        // Render the statement into a scratch buffer so its first token can be
        // inspected: Lua has no statement terminator, so a statement starting
        // with '(', '{', a string or a unary '-'/'~' could otherwise extend the
        // previous expression. A ';' separates them (and re-parses harmlessly).
        std::string saved;
        saved.swap(out);
        if (!statement(*stmt, inner_depth)) return false;
        std::string rendered;
        rendered.swap(out);
        out.swap(saved);
        if (previous_terminated && !rendered.empty()) {
            const char first = rendered.front();
            if (first == '(' || first == '{' || first == '"' || first == '\'' ||
                first == '-' || first == '~') {
                out += ';';
            }
        }
        out += '\n';
        out += indent(inner_depth);
        out += rendered;
        const std::string tag = list_tag(*stmt);
        previous_terminated = tag == "local" || tag == "assign" || tag == "call-stmt";
    }
    out += '\n';
    if (inner_depth > 0) out += indent(inner_depth - 1);
    return true;
}

inline bool SourceEmitter::statement(const Node& node, std::size_t depth) {
    if (++budget > (1u << 22)) return fail("statement budget exceeded");
    depth_ = depth;
    std::string tag;
    if (!tag_of(node, tag, "statement")) return false;
    std::vector<const Node*> parts;
    payload(node, parts);

    if (tag == "empty") { out += ';'; return true; }
    if (tag == "break") { out += "break"; return true; }
    if (tag == "goto") {
        if (parts.size() != 1) return fail("goto needs one label");
        if (!valid_name(parts[0]->text, "goto label")) return false;
        out += "goto ";
        out += parts[0]->text;
        return true;
    }
    if (tag == "label") {
        if (parts.size() != 1) return fail("label needs one name");
        if (!valid_name(parts[0]->text, "label name")) return false;
        out += "::";
        out += parts[0]->text;
        out += "::";
        return true;
    }
    if (tag == "local") {
        if (parts.size() != 2) return fail("local needs names and values");
        if (list_tag(*parts[0]) != "names") return fail("local names must be a 'names' list");
        std::vector<const Node*> names;
        payload(*parts[0], names);
        out += "local ";
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (i != 0) out += ", ";
            if (!declaration(*names[i], true)) return false;
        }
        if (list_tag(*parts[1]) != "values") return fail("local values must be a 'values' list");
        std::vector<const Node*> values;
        payload(*parts[1], values);
        if (!values.empty()) {
            out += " = ";
            if (!expression_list(values, 0, out)) return false;
        }
        return true;
    }
    if (tag == "assign") {
        if (parts.size() != 2) return fail("assign needs targets and values");
        if (list_tag(*parts[0]) != "targets") return fail("assign targets must be a 'targets' list");
        if (list_tag(*parts[1]) != "values") return fail("assign values must be a 'values' list");
        std::vector<const Node*> targets;
        std::vector<const Node*> values;
        payload(*parts[0], targets);
        payload(*parts[1], values);
        if (targets.empty()) return fail("assign needs at least one target");
        if (values.empty()) return fail("assign needs at least one value");
        if (!expression_list(targets, 0, out)) return false;
        out += " = ";
        if (!expression_list(values, 0, out)) return false;
        return true;
    }
    if (tag == "call-stmt") {
        if (parts.size() != 1) return fail("call statement needs one call expression");
        if (list_tag(*parts[0]) != "call" && list_tag(*parts[0]) != "method")
            return fail("call statement must hold a call expression");
        return expression(*parts[0], out);
    }
    if (tag == "do") {
        if (parts.size() != 1 || list_tag(*parts[0]) != "block")
            return fail("do needs a block");
        out += "do";
        if (!block(*parts[0], depth + 1)) return false;
        out += "end";
        return true;
    }
    if (tag == "while") {
        if (parts.size() != 2 || list_tag(*parts[1]) != "block")
            return fail("while needs a condition and a block");
        out += "while ";
        if (!expression(*parts[0], out)) return false;
        out += " do";
        if (!block(*parts[1], depth + 1)) return false;
        out += "end";
        return true;
    }
    if (tag == "repeat") {
        if (parts.size() != 2 || list_tag(*parts[0]) != "block")
            return fail("repeat needs a block and a condition");
        out += "repeat";
        if (!block(*parts[0], depth + 1)) return false;
        out += "until ";
        if (!expression(*parts[1], out)) return false;
        return true;
    }
    if (tag == "if") {
        if (parts.empty()) return fail("if needs at least one branch");
        bool first = true;
        for (const Node* branch : parts) {
            std::string branch_tag;
            if (!tag_of(*branch, branch_tag, "if branch")) return false;
            std::vector<const Node*> branch_parts;
            payload(*branch, branch_parts);
            if (branch_tag == "else") {
                if (branch_parts.size() != 1 || list_tag(*branch_parts[0]) != "block")
                    return fail("else needs a block");
                out += "else";
                if (!block(*branch_parts[0], depth + 1)) return false;
                continue;
            }
            if (branch_tag != "branch") return fail("unknown if branch '" + branch_tag + "'");
            if (branch_parts.size() != 2 || list_tag(*branch_parts[1]) != "block")
                return fail("branch needs a condition and a block");
            if (first) {
                out += "if ";
                first = false;
            } else {
                out += "elseif ";
            }
            if (!expression(*branch_parts[0], out)) return false;
            out += " then";
            if (!block(*branch_parts[1], depth + 1)) return false;
        }
        out += "end";
        return true;
    }
    if (tag == "for-num") {
        const Node* hint = nullptr;
        if (!parts.empty() && list_tag(*parts.back()) == "type-hint") {
            hint = parts.back();
            parts.pop_back();
        }
        if (parts.size() != 4 && parts.size() != 5)
            return fail("numeric for needs a variable, bounds and a block");
        const std::size_t block_index = parts.size() == 5 ? 4 : 3;
        if (list_tag(*parts[block_index]) != "block")
            return fail("numeric for needs a variable, bounds and a block");
        if (parts[0]->is_list) return fail("numeric for variable must be an atom");
        if (!valid_name(parts[0]->text, "numeric for variable")) return false;
        out += "for ";
        out += parts[0]->text;
        if (hint != nullptr && !type_hint(*hint, "type-hint", out)) return false;
        out += " = ";
        if (!expression(*parts[1], out)) return false;
        out += ", ";
        if (!expression(*parts[2], out)) return false;
        if (parts.size() == 5) {
            out += ", ";
            if (!expression(*parts[3], out)) return false;
        }
        out += " do";
        if (!block(*parts[block_index], depth + 1)) return false;
        out += "end";
        return true;
    }
    if (tag == "for-in") {
        if (parts.size() != 3 || list_tag(*parts[0]) != "names" || list_tag(*parts[1]) != "values" ||
            list_tag(*parts[2]) != "block")
            return fail("generic for needs names, values and a block");
        std::vector<const Node*> names;
        std::vector<const Node*> values;
        payload(*parts[0], names);
        payload(*parts[1], values);
        if (names.empty()) return fail("generic for needs at least one variable");
        out += "for ";
        for (std::size_t i = 0; i < names.size(); ++i) {
            if (i != 0) out += ", ";
            if (!declaration(*names[i], false)) return false;
        }
        out += " in ";
        if (!expression_list(values, 0, out)) return false;
        out += " do";
        if (!block(*parts[2], depth + 1)) return false;
        out += "end";
        return true;
    }
    if (tag == "function-decl") {
        if (parts.size() < 2) return fail("function declaration needs a path and a body");
        if (list_tag(*parts[0]) != "path") return fail("function declaration needs a 'path' list");
        std::vector<const Node*> path;
        payload(*parts[0], path);
        if (path.empty()) return fail("function declaration needs a name");
        out += "function ";
        for (std::size_t i = 0; i < path.size(); ++i) {
            if (i != 0) out += '.';
            if (path[i]->is_list) return fail("function path segments must be atoms");
            if (!valid_name(path[i]->text, "function name")) return false;
            out += path[i]->text;
        }
        std::size_t body_index = 1;
        if (list_tag(*parts[1]) == "method") {
            std::vector<const Node*> method;
            payload(*parts[1], method);
            if (method.size() != 1) return fail("method needs one name");
            out += ':';
            if (!valid_name(method[0]->text, "method name")) return false;
            out += method[0]->text;
            body_index = 2;
        }
        if (parts.size() != body_index + 1 || list_tag(*parts[body_index]) != "function")
            return fail("function declaration is missing its body");
        if (!function_body(*parts[body_index], body_index == 2)) return false;
        out += "end";
        return true;
    }
    if (tag == "local-function") {
        if (parts.size() != 2 || list_tag(*parts[1]) != "function")
            return fail("local function needs a name and a body");
        if (parts[0]->is_list) return fail("local function name must be an atom");
        if (!valid_name(parts[0]->text, "local function name")) return false;
        out += "local function ";
        out += parts[0]->text;
        if (!function_body(*parts[1])) return false;
        out += "end";
        return true;
    }
    if (tag == "return") {
        out += "return";
        if (!parts.empty()) {
            out += ' ';
            if (!expression_list(parts, 0, out)) return false;
        }
        return true;
    }
    return fail("unknown statement tag '" + tag + "'");
}

struct DirectiveParts {
    std::string name;
    std::string target;
    std::vector<std::string> params;
    std::optional<std::string> value;
};

inline bool directive_parts(const Node& node, DirectiveParts& out) {
    std::vector<const Node*> parts;
    payload(node, parts);
    for (const Node* part : parts) {
        const std::string tag = list_tag(*part);
        if (tag != "name" && tag != "target" && tag != "params" && tag != "value") continue;
        std::vector<const Node*> values;
        payload(*part, values);
        if (tag == "name") {
            if (values.size() != 1) return false;
            out.name = values[0]->text;
        } else if (tag == "target") {
            if (values.size() != 1) return false;
            out.target = values[0]->text;
        } else if (tag == "value") {
            if (out.value || values.size() != 1 || values[0]->is_list || !values[0]->quoted)
                return false;
            out.value = values[0]->text;
        } else {
            for (const Node* value : values) out.params.push_back(value->text);
        }
    }
    return true;
}

inline std::string format_directive(const DirectiveParts& parts) {
    std::string out = "{!";
    out += parts.name;
    if (!parts.target.empty()) {
        out += '#';
        out += parts.target;
    }
    if (!parts.params.empty()) {
        out += ":(";
        for (std::size_t i = 0; i < parts.params.size(); ++i) {
            if (i != 0) out += ", ";
            out += parts.params[i];
        }
        if (parts.value) {
            out += ", ";
            out += lua_quote(*parts.value);
        }
        out += ')';
    } else if (parts.value) {
        out += ':';
        out += lua_quote(*parts.value);
    }
    out += '}';
    return out;
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Symbol table. A deterministic lexical-scope walk producing scopes, bindings,
// globals, labels, gotos and the directives of a chunk.
// ---------------------------------------------------------------------------

namespace detail {

struct SymbolScope {
    std::size_t id = 0;
    std::size_t parent = 0;
    std::string kind;
    std::vector<std::string> bindings;
};

struct SymbolTable {
    std::vector<SymbolScope> scopes;
    std::vector<std::string> globals;
    std::vector<std::pair<std::string, Span>> labels;
    std::vector<std::pair<std::string, Span>> gotos;
    const std::vector<Directive>* directives = nullptr;
};

struct SymbolWalker {
    struct Frame {
        std::size_t id = 0;
        std::size_t scope_index = 0;
        std::size_t fn_depth = 0;
        std::vector<std::string> names;
    };

    SymbolTable table;
    std::vector<Frame> frames;
    std::size_t next_id = 1;
    std::size_t fn_depth = 0;

    std::size_t enter(const char* kind) {
        SymbolScope scope;
        scope.id = next_id++;
        scope.parent = frames.empty() ? 0 : frames.back().id;
        scope.kind = kind;
        table.scopes.push_back(std::move(scope));
        Frame frame;
        frame.id = table.scopes.back().id;
        frame.scope_index = table.scopes.size() - 1;
        frame.fn_depth = fn_depth;
        frames.push_back(std::move(frame));
        return frames.back().id;
    }
    void leave() { frames.pop_back(); }
    void declare(std::string_view name) {
        if (frames.empty()) return;
        frames.back().names.emplace_back(name);
        table.scopes[frames.back().scope_index].bindings.emplace_back(name);
    }
    bool resolvable(std::string_view name) const {
        for (std::size_t i = frames.size(); i-- > 0;)
            for (const std::string& candidate : frames[i].names)
                if (candidate == name) return true;
        return false;
    }
    void reference(std::string_view name) {
        if (resolvable(name)) return;
        for (const std::string& existing : table.globals)
            if (existing == name) return;
        table.globals.emplace_back(name);
    }

    void block(const Block& block, const char* kind) {
        enter(kind);
        for (const StmtPtr& node : block.statements) stmt(*node);
        leave();
    }

    void function(const Function& fn) {
        ++fn_depth;
        enter("function");
        if (fn.method) declare("self");
        for (const Param& param : fn.params) declare(param.name);
        for (const StmtPtr& node : fn.body.statements) stmt(*node);
        leave();
        --fn_depth;
    }

    void expr(const Expr& node) {
        switch (node.kind()) {
        case ExprKind::name:
            reference(node.get<NameExpr>()->name);
            break;
        case ExprKind::unary:
            expr(*node.get<UnaryExpr>()->operand);
            break;
        case ExprKind::binary:
            expr(*node.get<BinaryExpr>()->lhs);
            expr(*node.get<BinaryExpr>()->rhs);
            break;
        case ExprKind::index:
            expr(*node.get<IndexExpr>()->object);
            expr(*node.get<IndexExpr>()->key);
            break;
        case ExprKind::call: {
            const auto& call = *node.get<CallExpr>();
            expr(*call.callee);
            for (const ExprPtr& arg : call.args) expr(*arg);
            break;
        }
        case ExprKind::method_call: {
            const auto& call = *node.get<MethodCallExpr>();
            expr(*call.object);
            for (const ExprPtr& arg : call.args) expr(*arg);
            break;
        }
        case ExprKind::function:
            function(*node.get<FunctionExpr>()->function);
            break;
        case ExprKind::table:
            for (const TableField& field : node.get<TableExpr>()->fields) {
                if (field.key) expr(*field.key);
                if (field.value) expr(*field.value);
            }
            break;
        case ExprKind::paren:
            expr(*node.get<ParenExpr>()->inner);
            break;
        default:
            break;
        }
    }

    void expr_list(const std::vector<ExprPtr>& list) {
        for (const ExprPtr& item : list) expr(*item);
    }

    void stmt(const Stmt& node) {
        switch (node.kind()) {
        case StmtKind::local: {
            const auto& local = *node.get<LocalStmt>();
            expr_list(local.values);
            for (const LocalDecl& decl : local.names) declare(decl.name);
            break;
        }
        case StmtKind::assign: {
            const auto& assign = *node.get<AssignStmt>();
            expr_list(assign.targets);
            expr_list(assign.values);
            break;
        }
        case StmtKind::call:
            expr(*node.get<CallStmt>()->call);
            break;
        case StmtKind::do_:
            block(node.get<DoStmt>()->body, "block");
            break;
        case StmtKind::while_: {
            const auto& loop = *node.get<WhileStmt>();
            expr(*loop.cond);
            block(loop.body, "loop");
            break;
        }
        case StmtKind::repeat: {
            const auto& loop = *node.get<RepeatStmt>();
            enter("loop");
            for (const StmtPtr& inner : loop.body.statements) stmt(*inner);
            expr(*loop.cond);
            leave();
            break;
        }
        case StmtKind::if_: {
            const auto& branch = *node.get<IfStmt>();
            for (const IfClause& clause : branch.clauses) {
                expr(*clause.cond);
                block(clause.body, "block");
            }
            if (branch.else_body) block(*branch.else_body, "block");
            break;
        }
        case StmtKind::numeric_for: {
            const auto& loop = *node.get<NumericForStmt>();
            expr(*loop.init);
            expr(*loop.limit);
            if (loop.step) expr(*loop.step);
            enter("loop");
            declare(loop.var);
            for (const StmtPtr& inner : loop.body.statements) stmt(*inner);
            leave();
            break;
        }
        case StmtKind::generic_for: {
            const auto& loop = *node.get<GenericForStmt>();
            expr_list(loop.values);
            enter("loop");
            for (const LocalDecl& decl : loop.names) declare(decl.name);
            for (const StmtPtr& inner : loop.body.statements) stmt(*inner);
            leave();
            break;
        }
        case StmtKind::function_decl: {
            const auto& decl = *node.get<FunctionDeclStmt>();
            // A dotted path assigns into an existing value, so only the root
            // name is a reference; a bare name may be a new global binding.
            if (!decl.path.empty()) reference(decl.path.front());
            function(*decl.function);
            break;
        }
        case StmtKind::local_function: {
            const auto& decl = *node.get<LocalFunctionStmt>();
            declare(decl.name);
            function(*decl.function);
            break;
        }
        case StmtKind::goto_:
            table.gotos.emplace_back(node.get<GotoStmt>()->label, node.get<GotoStmt>()->label_span);
            break;
        case StmtKind::label:
            table.labels.emplace_back(node.get<LabelStmt>()->name, node.span);
            break;
        case StmtKind::return_:
            expr_list(node.get<ReturnStmt>()->values);
            break;
        default:
            break;
        }
    }
};

inline SymbolTable symbols_of(const Chunk& chunk) {
    SymbolWalker walker;
    walker.table.directives = &chunk.directives;
    walker.block(chunk.body, "chunk");
    return std::move(walker.table);
}

inline Node symbols_document(const SymbolTable& table, const Options& options) {
    Node root = Node::list("symtab");
    for (const SymbolScope& scope : table.scopes) {
        Node item = Node::list("scope");
        Node id = Node::list("id");
        push(id, Node::atom(std::to_string(scope.id)));
        push(item, std::move(id));
        Node parent = Node::list("parent");
        push(parent, Node::atom(std::to_string(scope.parent)));
        push(item, std::move(parent));
        Node kind = Node::list("kind");
        push(kind, Node::atom(scope.kind));
        push(item, std::move(kind));
        Node bindings = Node::list("bindings");
        for (const std::string& name : scope.bindings) push(bindings, Node::str(name));
        push(item, std::move(bindings));
        push(root, std::move(item));
    }
    for (const std::string& name : table.globals) {
        Node item = Node::list("global");
        push(item, Node::str(name));
        push(root, std::move(item));
    }
    for (const auto& label : table.labels) {
        Node item = Node::list("label");
        push(item, Node::str(label.first));
        if (options.spans) push(item, span_node(label.second));
        push(root, std::move(item));
    }
    for (const auto& go : table.gotos) {
        Node item = Node::list("goto");
        push(item, Node::str(go.first));
        if (options.spans) push(item, span_node(go.second));
        push(root, std::move(item));
    }
    if (table.directives != nullptr) {
        for (const Directive& directive : *table.directives)
            push(root, directive_fields(directive));
    }
    return root;
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

namespace detail {

inline bool valid_directive_name(const std::string& text) {
    return is_identifier(text) && !is_keyword(text);
}

inline bool emit_directives(const Node& directives, SourceEmitter& emitter) {
    std::vector<const Node*> items;
    payload(directives, items);
    for (const Node* item : items) {
        if (list_tag(*item) != "directive")
            return emitter.fail("directives may only contain 'directive' nodes");
        DirectiveParts parts;
        if (!directive_parts(*item, parts)) return emitter.fail("malformed directive");
        if (!valid_directive_name(parts.name))
            return emitter.fail("invalid directive name '" + parts.name + "'");
        if (!parts.target.empty() && !valid_directive_name(parts.target))
            return emitter.fail("invalid directive target '" + parts.target + "'");
        for (const std::string& param : parts.params)
            if (!valid_directive_name(param))
                return emitter.fail("invalid directive parameter '" + param + "'");
        emitter.out += format_directive(parts);
        emitter.out += '\n';
    }
    return true;
}

}  // namespace detail

/// Emit Lua source from a serialized document. `format` selects the reader;
/// `sexpr` is the canonical form. The result is validated structurally and
/// never throws for malformed input.
inline EmitResult emit_source(std::string_view text, Format format, const Limits& limits = {}) {
    EmitResult result;
    detail::Node root;
    std::string error;
    if (!detail::read_document(text, format, limits, root, error)) {
        result.error = std::move(error);
        return result;
    }
    const std::string tag = detail::list_tag(root);
    detail::SourceEmitter emitter;
    if (tag == "chunk") {
        std::vector<const detail::Node*> parts;
        detail::payload(root, parts);
        const detail::Node* block = nullptr;
        for (const detail::Node* part : parts) {
            const std::string part_tag = detail::list_tag(*part);
            if (part_tag == "directives") {
                if (!detail::emit_directives(*part, emitter)) {
                    result.error = emitter.error;
                    return result;
                }
            } else if (part_tag == "block") {
                if (block != nullptr) {
                    result.error = "chunk has more than one block";
                    return result;
                }
                block = part;
            }
        }
        if (block == nullptr) {
            result.error = "chunk is missing its block";
            return result;
        }
        if (!emitter.block(*block, 0)) {
            result.error = emitter.error;
            return result;
        }
    } else if (tag == "block") {
        if (!emitter.block(root, 0)) {
            result.error = emitter.error;
            return result;
        }
    } else {
        result.error = "root node must be 'chunk' or 'block', got '" + tag + "'";
        return result;
    }
    std::string source = std::move(emitter.out);
    if (!source.empty() && source.front() == '\n') source.erase(source.begin());
    result.ok = true;
    result.source = std::move(source);
    return result;
}

inline EmitResult emit_source(std::string_view text, const Limits& limits = {}) {
    return emit_source(text, Format::sexpr, limits);
}

/// Throwing convenience wrapper around `emit_source` for C++ callers.
inline std::string emit_source_checked(std::string_view text, Format format = Format::sexpr,
                                       const Limits& limits = {}) {
    EmitResult result = emit_source(text, format, limits);
    if (!result.ok) throw Error(Span{}, result.error, ErrorCategory::syntax);
    return std::move(result.source);
}

// --- serialization ---------------------------------------------------------

inline std::string serialize(const Chunk& chunk, const Options& options = {}) {
    detail::Node root = detail::chunk_doc(chunk, options);
    std::string out;
    detail::write_document(root, options.format, out);
    return out;
}

inline std::string serialize(const Block& block, const Options& options = {}) {
    detail::Node root = detail::block_root_doc(block, options);
    std::string out;
    detail::write_document(root, options.format, out);
    return out;
}

inline std::string serialize(const Stmt& stmt, const Options& options = {}) {
    detail::Node root = detail::stmt_root_doc(stmt, options);
    std::string out;
    detail::write_document(root, options.format, out);
    return out;
}

inline std::string serialize(const Expr& expr, const Options& options = {}) {
    detail::Node root = detail::expr_root_doc(expr, options);
    std::string out;
    detail::write_document(root, options.format, out);
    return out;
}

inline std::string serialize(const Chunk& chunk, Format format, bool semantic = false,
                             bool spans = false) {
    Options options;
    options.format = format;
    options.semantic = semantic;
    options.spans = spans;
    return serialize(chunk, options);
}

inline std::string serialize(const Block& block, Format format, bool semantic = false,
                             bool spans = false) {
    Options options;
    options.format = format;
    options.semantic = semantic;
    options.spans = spans;
    return serialize(block, options);
}

inline std::string serialize(const Stmt& stmt, Format format, bool semantic = false,
                             bool spans = false) {
    Options options;
    options.format = format;
    options.semantic = semantic;
    options.spans = spans;
    return serialize(stmt, options);
}

inline std::string serialize(const Expr& expr, Format format, bool semantic = false,
                             bool spans = false) {
    Options options;
    options.format = format;
    options.semantic = semantic;
    options.spans = spans;
    return serialize(expr, options);
}

/// Parse Lua source and serialize the resulting chunk.
inline std::string serialize(std::string_view source, const Options& options = {}) {
    const Chunk chunk = ccamr::parse(source);
    return serialize(chunk, options);
}

/// Serialize to an arbitrary sink (memory, file or mmap).
inline void serialize_to(Sink& sink, const Chunk& chunk, const Options& options = {}) {
    const std::string bytes = serialize(chunk, options);
    sink.write(bytes);
}

inline void serialize_to(Sink& sink, const Block& block, const Options& options = {}) {
    const std::string bytes = serialize(block, options);
    sink.write(bytes);
}

/// Write a serialized chunk to `path`; returns the number of bytes written.
inline std::size_t serialize_file(const std::string& path, const Chunk& chunk,
                                  const Options& options = {}) {
    const std::string bytes = serialize(chunk, options);
    FileSink sink(path);
    sink.write(bytes);
    sink.finish();
    return bytes.size();
}

inline std::size_t serialize_file(const std::string& path, const Block& block,
                                  const Options& options = {}) {
    const std::string bytes = serialize(block, options);
    FileSink sink(path);
    sink.write(bytes);
    sink.finish();
    return bytes.size();
}

/// Write a serialized chunk through a memory-mapped file of `capacity` bytes.
/// Where `mmap` is unavailable the sink falls back to buffered writes.
inline std::size_t serialize_mmap(const std::string& path, std::size_t capacity,
                                  const Chunk& chunk, const Options& options = {}) {
    const std::string bytes = serialize(chunk, options);
    if (bytes.size() > capacity)
        throw std::runtime_error("ast_sexpr: serialized chunk exceeds mmap capacity");
    MmapSink sink(path, capacity);
    sink.write(bytes);
    sink.finish();
    return bytes.size();
}

// --- format conversion -----------------------------------------------------

/// Re-encode a serialized document from one format to another without touching
/// the AST interpretation. Returns false with a diagnostic on malformed input.
inline bool convert(std::string_view text, Format from, Format to, const Limits& limits,
                    std::string& out, std::string& error) {
    detail::Node root;
    if (!detail::read_document(text, from, limits, root, error)) return false;
    out.clear();
    detail::write_document(root, to, out);
    return true;
}

/// Throwing form of `convert`.
inline std::string convert(std::string_view text, Format from, Format to,
                           const Limits& limits = {}) {
    std::string out;
    std::string error;
    if (!convert(text, from, to, limits, out, error))
        throw Error(Span{}, "ast_sexpr: " + error, ErrorCategory::syntax);
    return out;
}

/// Convert a canonical S-expression document to `to`.
inline std::string convert(std::string_view text, Format to, const Limits& limits = {}) {
    return convert(text, Format::sexpr, to, limits);
}

// --- symbol table ----------------------------------------------------------

inline std::string serialize_symbols(const Chunk& chunk, const Options& options = {}) {
    const detail::SymbolTable table = detail::symbols_of(chunk);
    const detail::Node root = detail::symbols_document(table, options);
    std::string out;
    detail::write_document(root, options.format, out);
    return out;
}

inline std::string serialize_symbols(const Chunk& chunk, Format format, bool spans = false) {
    Options options;
    options.format = format;
    options.spans = spans;
    return serialize_symbols(chunk, options);
}

inline std::string serialize_symbols(std::string_view source, const Options& options = {}) {
    const Chunk chunk = ccamr::parse(source);
    return serialize_symbols(chunk, options);
}

}  // namespace ccamr::sexpr
