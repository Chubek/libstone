#pragma once
/// @file stdlib_meta.hpp
/// @implstring CCAMR `meta` standard library: exposes the frontend (lexer and
/// parser), the multi-format AST serializer and the symbol table to Lua, loads
/// S-expressions back into runnable chunks, and hosts the in-process
/// procedural-macro engine, CCAMR library loading and the PPX entry point.
///
/// Everything here is a thin, policy-checked adapter over the C++ frontend:
///
///   * `meta.lex` / `meta.parse` expose `ccamr::lex` / `ccamr::parse`.
///   * `meta.serialize` / `meta.serialize_file` expose
///     `ccamr::sexpr::serialize` in all four formats, sink-agnostically: the
///     default returns the document in memory, `sink = "file"` / `"mmap"`
///     writes it to disk under the host's write policy.
///   * `meta.load_sexpr` / `meta.run_sexpr` validate a serialized document with
///     `ccamr::sexpr::emit_source`, then compile and run the equivalent Lua.
///   * `meta.ast` / `meta.symbols` / `meta.symtab` return the *current* program
///     (the last parsed or loaded AST) in the shared node vocabulary documented
///     by `stdlib_ppx.hpp`: a node is `{ tag = "...", children = { ... } }`, a
///     bare atom is a plain string and a quoted string atom is the `@string`
///     node. `meta.rewrite.*` edit that vocabulary in place and `meta.set_ast`
///     validates and adopts an edited tree.
///   * `meta.directives` returns the non-executable annotations attached to
///     the current program, including any string payload as `value`.
///   * `meta.expand_directives` is the procedural-macro engine: it calls a Lua
///     function named after each directive and adopts the AST it returns.
///   * `meta.load_library` searches a colon-separated CCAMR path for `.lua`,
///     `.luac` and `.so` modules; `meta.library_path` / `meta.set_library_path`
///     manage that path.
///   * `meta.ppx` delegates to `ccamr::stdlib::ppx::rewrite`.
///
/// The current program is stored as a canonical S-expression string in the
/// per-state registry (`__ccamr.meta.program`); a Lua table cannot be kept
/// there because registry values are not GC roots. Every mutation re-validates
/// the document (`emit_source`), re-parses the emitted Lua and only then
/// commits, so an AST the parser cannot accept never becomes the program.
///
/// No global mutable state: every seam is looked up on the `State` passed to
/// the call. A state with no attached VM cannot build tables or call Lua
/// functions, and those operations raise `ErrorKind::unsupported` explicitly.
#include "ast_sexpr.hpp"
#include "directive.hpp"
#include "host_policy.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "state.hpp"
#include "stdlib.hpp"
#include "stdlib_ppx.hpp"
#include "stdlib_table.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib::meta {

using ResultList = std::vector<Value>;

/// Canonical S-expression of the current program (a registry string).
inline constexpr const char* kProgramKey = "__ccamr.meta.program";
/// Colon-separated CCAMR library search path (a registry string).
inline constexpr const char* kPathKey = "__ccamr.meta.path";
/// Optional multi seam `(absolute-path) -> table` for native CCAMR libraries.
inline constexpr const char* kNativeLibrary = "__ccamr.meta.native_library";
/// Field marking a `meta.quote` wrapper.
inline constexpr const char* kQuoteField = "__ccamr_quote";
/// Shared quoted-string node tag (see `stdlib_ppx.hpp`).
inline constexpr std::string_view kStringTag = "@string";

namespace detail {

namespace px = ccamr::stdlib::ppx::detail;

inline bool is_table_value(const Value& value) noexcept {
    return std::string_view(value.type()) == "table";
}

inline std::string_view type_of(const Value& value) noexcept { return value.type(); }

inline const Value& arg(std::span<const Value> args, std::size_t index) noexcept {
    return index < args.size() ? args[index] : kNil;
}

inline const std::string& string_arg(std::span<const Value> args, std::size_t index,
                                     Span where, std::string_view name) {
    if (index < args.size()) {
        if (const auto* text = args[index].as_string()) return *text;
    }
    ccamr::stdlib::detail::type_error(where, name, index + 1, "string",
                                      ccamr::stdlib::detail::arg_type(args, index));
}

inline std::size_t transfer_limit(const State& state) noexcept {
    const std::size_t host = state.capabilities().max_bytes == 0
                                 ? std::size_t{1}
                                 : state.capabilities().max_bytes;
    return std::min(state.limits().source_bytes, host);
}

inline void check_size(std::size_t size, std::size_t limit, Span where,
                       std::string_view name) {
    if (size > limit)
        raise(ErrorKind::limit, where, std::string(name) + ": byte limit exceeded");
}

// --- table seams -----------------------------------------------------------
//
// `stdlib_table.hpp` is included above, but the helpers are re-declared here so
// this header never depends on include order: the VM registers the seams and a
// state without them reports `unsupported` instead of dereferencing null.

inline Value table_new(State& state, Span where) {
    const NativeFn* fn = state.find_function(ccamr::stdlib::detail::kTableNew);
    if (fn == nullptr)
        ccamr::stdlib::detail::unsupported(
            where, "meta", "table storage is not attached to this State");
    return (*fn)(state, {}, where);
}

inline Value table_get(State& state, const Value& table, const Value& key, Span where) {
    const NativeFn* fn = state.find_function(ccamr::stdlib::detail::kTableGet);
    if (fn == nullptr)
        ccamr::stdlib::detail::unsupported(
            where, "meta", "table storage is not attached to this State");
    const std::array<Value, 2> call{{table, key}};
    return (*fn)(state, std::span<const Value>(call.data(), call.size()), where);
}

inline void table_set(State& state, const Value& table, const Value& key, const Value& value,
                      Span where) {
    const NativeFn* fn = state.find_function(ccamr::stdlib::detail::kTableSet);
    if (fn == nullptr)
        ccamr::stdlib::detail::unsupported(
            where, "meta", "table storage is not attached to this State");
    const std::array<Value, 3> call{{table, key, value}};
    (void)(*fn)(state, std::span<const Value>(call.data(), call.size()), where);
}

inline std::int64_t table_len(State& state, const Value& table, Span where) {
    const NativeFn* fn = state.find_function(ccamr::stdlib::detail::kTableLen);
    if (fn == nullptr)
        ccamr::stdlib::detail::unsupported(
            where, "meta", "table storage is not attached to this State");
    const std::array<Value, 1> call{{table}};
    const Value length = (*fn)(state, std::span<const Value>(call.data(), call.size()), where);
    if (const std::int64_t* integer = length.as_integer()) return *integer;
    std::int64_t out = 0;
    if (tointeger(length, out)) return out;
    ccamr::stdlib::detail::runtime_error(
        where, "meta: table length primitive did not return an integer");
}

inline Value table_get_int(State& state, const Value& table, std::int64_t index, Span where) {
    return table_get(state, table, Value(index), where);
}

inline void table_set_int(State& state, const Value& table, std::int64_t index,
                          const Value& value, Span where) {
    table_set(state, table, Value(index), value, where);
}

// --- current program -------------------------------------------------------

inline void store_program(State& state, std::string sexpr_text) {
    state.register_value(kProgramKey, Value(std::move(sexpr_text)));
}

inline const std::string* program(const State& state) {
    const Value* stored = state.find_value(kProgramKey);
    return stored != nullptr && stored->is_string() ? stored->as_string() : nullptr;
}

inline std::string emit_program(State& state, Span where, std::string_view name) {
    const std::string* stored = program(state);
    if (stored == nullptr)
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": no program has been parsed or loaded");
    const sexpr::EmitResult emitted = sexpr::emit_source(*stored, state.limits());
    if (!emitted.ok)
        raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + emitted.error);
    return emitted.source;
}

inline Chunk program_chunk(State& state, Span where, std::string_view name) {
    return ccamr::parse(emit_program(state, where, name), state.limits());
}

inline Chunk parse_source(State& state, std::string_view source, Span where,
                          std::string_view name) {
    check_size(source.size(), state.limits().source_bytes, where, name);
    try {
        return ccamr::parse(source, state.limits());
    } catch (const Error& error) {
        const ErrorKind kind =
            error.category() == ErrorCategory::limit ? ErrorKind::limit : ErrorKind::compile;
        raise(kind, where, std::string(name) + ": " + error.what());
    }
}

// --- node tables -----------------------------------------------------------

/// Parse a canonical S-expression document into the shared Lua node vocabulary.
inline Value ast_table(State& state, std::string_view sexpr_text, Span where,
                       std::string_view name) {
    check_size(sexpr_text.size(), state.limits().source_bytes, where, name);
    px::Tree tree;
    px::Reader reader(sexpr_text, state.limits());
    std::string error;
    if (!reader.parse(tree, error))
        raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + error);
    return px::to_lua(state, tree, tree.root, where);
}

/// Serialize a Lua node table back to canonical S-expression text.
inline std::string tree_to_sexpr(State& state, const Value& node, Span where,
                                 std::string_view name) {
    const px::Tree tree = px::tree_of(state, node, where, name);
    std::string out;
    std::string error;
    if (!px::write_node(tree, tree.root, out, 0, state.limits(), error))
        raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + error);
    check_size(out.size(), state.limits().source_bytes, where, name);
    return out;
}

/// Validate a canonical document and commit it as the current program.
inline void commit_program(State& state, std::string_view sexpr_text, Span where,
                           std::string_view name) {
    const sexpr::EmitResult emitted = sexpr::emit_source(sexpr_text, state.limits());
    if (!emitted.ok)
        raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + emitted.error);
    // Re-parse the emitted Lua so the stored document is exactly what the
    // parser accepts; `emit_source` already normalised it, but a second pass
    // keeps the invariant local and catches future grammar drift.
    const Chunk chunk = ccamr::parse(emitted.source, state.limits());
    store_program(state, sexpr::serialize(chunk));
}

// --- options ---------------------------------------------------------------

inline sexpr::Format format_arg(std::span<const Value> args, std::size_t index, Span where,
                                std::string_view name) {
    if (index >= args.size() || args[index].is_nil()) return sexpr::Format::sexpr;
    const std::string& text = string_arg(args, index, where, name);
    sexpr::Format format{};
    if (!sexpr::format_from_name(text, format))
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": unknown format '" + text +
                  "' (expected sexpr, json, yaml or bson)");
    return format;
}

inline void parse_options(State& state, const Value& opts, sexpr::Options& out, Span where,
                          std::string_view name) {
    if (opts.is_nil()) return;
    if (!is_table_value(opts))
        ccamr::stdlib::detail::type_error(where, name, 2, "table", type_of(opts));
    const Value format = table_get(state, opts, Value("format"), where);
    if (!format.is_nil()) {
        if (!format.is_string())
            raise(ErrorKind::invalid_argument, where,
                  std::string(name) + ": option 'format' must be a string");
        sexpr::Format parsed{};
        if (!sexpr::format_from_name(*format.as_string(), parsed))
            raise(ErrorKind::invalid_argument, where,
                  std::string(name) + ": unknown format '" + *format.as_string() + "'");
        out.format = parsed;
    }
    const Value semantic = table_get(state, opts, Value("semantic"), where);
    if (!semantic.is_nil()) out.semantic = semantic.truthy();
    const Value spans = table_get(state, opts, Value("spans"), where);
    if (!spans.is_nil()) out.spans = spans.truthy();
}

// --- serialization ---------------------------------------------------------

inline std::string serialize_value(State& state, const Value& value,
                                   const sexpr::Options& options, Span where,
                                   std::string_view name) {
    if (value.is_string()) {
        const Chunk chunk = parse_source(state, *value.as_string(), where, name);
        return sexpr::serialize(chunk, options);
    }
    if (!is_table_value(value))
        ccamr::stdlib::detail::type_error(where, name, 1, "string or node table", type_of(value));
    const std::string sexpr_text = tree_to_sexpr(state, value, where, name);
    if (options.format == sexpr::Format::sexpr) return sexpr_text;
    try {
        return sexpr::convert(sexpr_text, sexpr::Format::sexpr, options.format, state.limits());
    } catch (const Error& error) {
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": " + error.what());
    }
}

// --- directive tables ------------------------------------------------------

inline Value span_table(State& state, Span span, Span where) {
    Value table = table_new(state, where);
    table_set(state, table, Value("begin"), Value(static_cast<std::int64_t>(span.begin.offset)),
              where);
    table_set(state, table, Value("end"), Value(static_cast<std::int64_t>(span.end.offset)),
              where);
    return table;
}

inline Value directive_table(State& state, const Directive& directive, Span where) {
    Value table = table_new(state, where);
    table_set(state, table, Value("name"), Value(directive.name), where);
    table_set(state, table, Value("target"), Value(directive.target), where);
    Value params = table_new(state, where);
    std::int64_t position = 0;
    for (const std::string& param : directive.params)
        table_set_int(state, params, ++position, Value(param), where);
    table_set(state, table, Value("params"), params, where);
    if (directive.value)
        table_set(state, table, Value("value"), Value(*directive.value), where);
    table_set(state, table, Value("span"), span_table(state, directive.span, where), where);
    table_set(state, table, Value("has_statement"), Value(directive.has_statement), where);
    if (directive.has_statement)
        table_set(state, table, Value("statement_span"),
                  span_table(state, directive.statement_span, where), where);
    return table;
}

/// Remove the `(directive (name ...) (target ...))` with the given name/target
/// from a serialized `(chunk (directives ...) ...)` document. Returns false only
/// when the document does not parse.
inline bool remove_directive(State& state, std::string& sexpr_text, std::string_view name,
                             std::string_view target, Span where, std::string_view what) {
    px::Tree tree;
    px::Reader reader(sexpr_text, state.limits());
    std::string error;
    if (!reader.parse(tree, error))
        raise(ErrorKind::invalid_argument, where, std::string(what) + ": " + error);
    px::Node& root = tree.nodes[tree.root];
    for (px::Item& item : root.children) {
        if (item.child == px::Item::none) continue;
        px::Node& scope = tree.nodes[item.child];
        if (scope.tag != "directives") continue;
        for (auto it = scope.children.begin(); it != scope.children.end(); ++it) {
            if (it->child == px::Item::none) continue;
            px::Node& directive = tree.nodes[it->child];
            if (directive.tag != "directive") continue;
            std::string found_name;
            std::string found_target;
            for (px::Item& field : directive.children) {
                if (field.child == px::Item::none) continue;
                px::Node& node = tree.nodes[field.child];
                if (node.tag == "name" && !node.children.empty())
                    found_name = node.children.front().atom;
                else if (node.tag == "target" && !node.children.empty())
                    found_target = node.children.front().atom;
            }
            if (found_name != name || found_target != target) continue;
            scope.children.erase(it);
            sexpr_text.clear();
            if (!px::write_node(tree, tree.root, sexpr_text, 0, state.limits(), error))
                raise(ErrorKind::invalid_argument, where, std::string(what) + ": " + error);
            return true;
        }
    }
    sexpr_text.clear();
    if (!px::write_node(tree, tree.root, sexpr_text, 0, state.limits(), error))
        raise(ErrorKind::invalid_argument, where, std::string(what) + ": " + error);
    return true;
}

// --- chunk loading ---------------------------------------------------------

inline Value call_first(State& state, const NativeFn* single, const NativeMultiFn* multi,
                        std::span<const Value> args, Span where) {
    if (single != nullptr) return (*single)(state, args, where);
    if (multi != nullptr) {
        const ValueList results = (*multi)(state, args, where);
        return results.empty() ? Value() : results[0];
    }
    return Value();
}

inline Value load_source(State& state, std::string source, std::string chunkname,
                         std::string mode, Span where, std::string_view name) {
    const NativeFn* single = state.find_function(ccamr::stdlib::detail::kHostLoad);
    const NativeMultiFn* multi = state.find_multi_function(ccamr::stdlib::detail::kHostLoad);
    if (single == nullptr && multi == nullptr)
        native_seams::unsupported(where, name,
                                  "no chunk compiler is registered (__ccamr.host.load)");
    const std::array<Value, 3> args{
        {Value(std::move(source)), Value(std::move(chunkname)), Value(std::move(mode))}};
    return call_first(state, single, multi, std::span<const Value>(args.data(), args.size()),
                      where);
}

inline Value load_file(State& state, std::string path, std::string mode, Span where,
                       std::string_view name) {
    const NativeFn* single = state.find_function(ccamr::stdlib::detail::kHostLoadFile);
    const NativeMultiFn* multi =
        state.find_multi_function(ccamr::stdlib::detail::kHostLoadFile);
    if (single == nullptr && multi == nullptr)
        native_seams::unsupported(where, name,
                                  "no chunk file compiler is registered "
                                  "(__ccamr.host.loadfile)");
    const std::array<Value, 2> args{{Value(std::move(path)), Value(std::move(mode))}};
    return call_first(state, single, multi, std::span<const Value>(args.data(), args.size()),
                      where);
}

// --- function lookup -------------------------------------------------------

/// Invoke the chunk-loader seam `__ccamr.host.load`, which the VM registers as
/// a multi-result native (`load` returns `fn, err`). A single-result
/// registration (used by tests and some embedders) is accepted too.
inline Value call_loader(State& state, std::span<const Value> args, Span where,
                         std::string_view what) {
    if (const NativeMultiFn* multi = state.find_multi_function(ccamr::stdlib::detail::kHostLoad)) {
        ValueList produced = (*multi)(state, args, where);
        return produced.empty() ? Value() : produced.front();
    }
    if (const NativeFn* single = state.find_function(ccamr::stdlib::detail::kHostLoad))
        return (*single)(state, args, where);
    native_seams::unsupported(
        where, what, "no chunk compiler is registered (__ccamr.host.load)");
}

inline Value lookup_function(State& state, std::string_view name, Span where,
                             std::string_view what) {
    const NativeFn* lookup = state.find_function(native_seams::kNativeValue);
    if (lookup == nullptr)
        native_seams::unsupported(
            where, what,
            "this State has no attached VM to resolve a Lua function (no "
            "__ccamr.native.value seam)");
    const std::array<Value, 1> call{{Value(std::string(name))}};
    return (*lookup)(state, std::span<const Value>(call.data(), call.size()), where);
}

// --- node-table helpers ----------------------------------------------------

inline Value node_arg(std::span<const Value> args, std::size_t index, Span where,
                      std::string_view name) {
    const Value& value = arg(args, index);
    if (!is_table_value(value))
        ccamr::stdlib::detail::type_error(where, name, index + 1, "table", ccamr::stdlib::detail::arg_type(args, index));
    return value;
}

inline Value children_of(State& state, const Value& node, Span where, std::string_view name) {
    Value children = table_get(state, node, Value("children"), where);
    if (children.is_nil()) {
        children = table_new(state, where);
        table_set(state, node, Value("children"), children, where);
        return children;
    }
    if (!is_table_value(children))
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": node field 'children' must be a table");
    return children;
}

}  // namespace detail

// ---------------------------------------------------------------------------
// Frontend: lexer and parser
// ---------------------------------------------------------------------------

/// `meta.lex(source) -> { {kind=, text=, begin=, end=, quote=, bracket=}, ... }`.
inline ResultList lex(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.lex";
    const auto& source = detail::string_arg(args, 0, where, name);
    detail::check_size(source.size(), state.limits().source_bytes, where, name);
    const std::vector<Token> tokens = ccamr::lex(source, state.limits());
    Value list = detail::table_new(state, where);
    std::int64_t position = 0;
    for (const Token& token : tokens) {
        Value entry = detail::table_new(state, where);
        detail::table_set(state, entry, Value("kind"), Value(to_string(token.kind)), where);
        detail::table_set(state, entry, Value("text"), Value(token.text), where);
        detail::table_set(state, entry, Value("begin"),
                          Value(static_cast<std::int64_t>(token.span.begin.offset)), where);
        detail::table_set(state, entry, Value("end"),
                          Value(static_cast<std::int64_t>(token.span.end.offset)), where);
        if (token.string_quote != '\0')
            detail::table_set(state, entry, Value("quote"),
                              Value(std::string(1, token.string_quote)), where);
        if (token.bracket_level != 0)
            detail::table_set(state, entry, Value("bracket"),
                              Value(static_cast<std::int64_t>(token.bracket_level)), where);
        detail::table_set_int(state, list, ++position, entry, where);
    }
    return {list};
}

/// `meta.parse(source [, options]) -> node`. Parses Lua source, stores it as the
/// current program and returns its AST in the shared node vocabulary.
inline ResultList parse(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.parse";
    const auto& source = detail::string_arg(args, 0, where, name);
    const Chunk chunk = detail::parse_source(state, source, where, name);
    sexpr::Options options;
    detail::parse_options(state, detail::arg(args, 1), options, where, name);
    std::string canonical = sexpr::serialize(chunk, options);
    if (options.format != sexpr::Format::sexpr) {
        try {
            canonical = sexpr::convert(canonical, options.format, sexpr::Format::sexpr,
                                       state.limits());
        } catch (const Error& error) {
            raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + error.what());
        }
    }
    // Build the node table before committing: a state without table storage
    // must not end up holding a program the caller never received.
    Value node = detail::ast_table(state, canonical, where, name);
    detail::store_program(state, canonical);
    return {node};
}

/// `meta.set_ast(node) -> true`. Validates a node table and commits it.
inline ResultList set_ast(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.set_ast";
    const Value node = detail::node_arg(args, 0, where, name);
    const std::string sexpr_text = detail::tree_to_sexpr(state, node, where, name);
    detail::commit_program(state, sexpr_text, where, name);
    return {Value(true)};
}

/// `meta.ast() -> node`. The current program's AST.
inline ResultList ast(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.ast";
    (void)args;
    const std::string* stored = detail::program(state);
    if (stored == nullptr)
        raise(ErrorKind::invalid_argument, where,
              "meta.ast: no program has been parsed or loaded");
    return {detail::ast_table(state, *stored, where, name)};
}

/// `meta.symbols([options]) -> node`. The current program's symbol table. The
/// result is always the shared node vocabulary, so `options.format` is ignored;
/// `semantic` and `spans` are honoured.
inline ResultList symbols(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.symbols";
    sexpr::Options options;
    detail::parse_options(state, detail::arg(args, 0), options, where, name);
    options.format = sexpr::Format::sexpr;
    const Chunk chunk = detail::program_chunk(state, where, name);
    const std::string table = sexpr::serialize_symbols(chunk, options);
    return {detail::ast_table(state, table, where, name)};
}

/// `meta.directives([source [, target]]) -> { {name=, target=, params=, value?=}, ... }`.
inline ResultList directives(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.directives";
    Chunk chunk;
    if (!args.empty() && !args[0].is_nil()) {
        const auto& source = detail::string_arg(args, 0, where, name);
        chunk = detail::parse_source(state, source, where, name);
    } else {
        chunk = detail::program_chunk(state, where, name);
    }
    std::string filter;
    bool has_filter = false;
    if (args.size() >= 2 && !args[1].is_nil()) {
        filter = detail::string_arg(args, 1, where, name);
        has_filter = true;
    }
    Value list = detail::table_new(state, where);
    std::int64_t position = 0;
    for (const Directive& directive : chunk.directives) {
        if (has_filter && directive.target != filter) continue;
        detail::table_set_int(state, list, ++position,
                              detail::directive_table(state, directive, where), where);
    }
    return {list};
}

// ---------------------------------------------------------------------------
// Serialization
// ---------------------------------------------------------------------------

/// `meta.serialize(value [, options]) -> string | bytes`. `value` is Lua source
/// or a node table. Options: `format`, `semantic`, `spans`, `sink`
/// (`"string"`, `"file"` or `"mmap"`), `path`/`output` (string) and `capacity`
/// (mmap only, bytes). Without a sink the document is returned in memory;
/// `file`/`mmap` require the `io` capability and a write root covering `path`.
inline ResultList serialize(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.serialize";
    const Value& value = detail::arg(args, 0);
    if (value.is_nil())
        raise(ErrorKind::invalid_argument, where,
              "meta.serialize: expected Lua source or a node table");
    sexpr::Options options;
    detail::parse_options(state, detail::arg(args, 1), options, where, name);
    std::string out = detail::serialize_value(state, value, options, where, name);
    detail::check_size(out.size(), detail::transfer_limit(state), where, name);

    const Value& opts = detail::arg(args, 1);
    std::string sink = "string";
    std::string path;
    std::int64_t capacity = 0;
    if (detail::is_table_value(opts)) {
        const Value sink_value = detail::table_get(state, opts, Value("sink"), where);
        if (!sink_value.is_nil()) {
            if (!sink_value.is_string())
                raise(ErrorKind::invalid_argument, where,
                      "meta.serialize: option 'sink' must be a string");
            sink = *sink_value.as_string();
        }
        for (const char* key : {"path", "output"}) {
            const Value path_value = detail::table_get(state, opts, Value(key), where);
            if (path_value.is_nil()) continue;
            if (!path_value.is_string())
                raise(ErrorKind::invalid_argument, where,
                      std::string("meta.serialize: option '") + key + "' must be a string");
            path = *path_value.as_string();
        }
        const Value file_value = detail::table_get(state, opts, Value("file"), where);
        if (file_value.truthy() && sink == "string") sink = "file";
        const Value capacity_value = detail::table_get(state, opts, Value("capacity"), where);
        if (!capacity_value.is_nil() && !tointeger(capacity_value, capacity))
            raise(ErrorKind::invalid_argument, where,
                  "meta.serialize: option 'capacity' must be an integer");
    }
    if (sink == "string") {
        if (!path.empty())
            raise(ErrorKind::invalid_argument, where,
                  "meta.serialize: option 'path' requires sink = 'file' or 'mmap'");
        return {Value(std::move(out))};
    }
    if (sink != "file" && sink != "mmap")
        raise(ErrorKind::invalid_argument, where,
              "meta.serialize: unknown sink '" + sink + "' (expected string, file or mmap)");
    if (path.empty())
        raise(ErrorKind::invalid_argument, where,
              "meta.serialize: sink '" + sink + "' requires option 'path'");
    require_write(state, where, name, path);
    try {
        if (sink == "file") {
            sexpr::FileSink target(path);
            target.write(out);
            target.finish();
        } else {
            std::size_t bytes = out.size();
            if (capacity > 0) {
                if (static_cast<std::uint64_t>(capacity) > detail::transfer_limit(state))
                    raise(ErrorKind::limit, where,
                          "meta.serialize: mmap capacity exceeds the host byte limit");
                if (static_cast<std::size_t>(capacity) < out.size())
                    raise(ErrorKind::invalid_argument, where,
                          "meta.serialize: mmap capacity is smaller than the document");
                bytes = static_cast<std::size_t>(capacity);
            }
            sexpr::MmapSink target(path, bytes);
            target.write(out);
            target.finish();
        }
    } catch (const Error&) {
        throw;
    } catch (const std::exception& error) {
        raise(ErrorKind::runtime, where, std::string(name) + ": " + error.what());
    }
    return {Value(static_cast<std::int64_t>(out.size()))};
}

/// `meta.serialize_file(path, value [, options]) -> bytes`. Requires the `io`
/// capability and a write root covering `path`.
inline ResultList serialize_file(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.serialize_file";
    const auto& path = detail::string_arg(args, 0, where, name);
    const Value& value = detail::arg(args, 1);
    if (value.is_nil())
        raise(ErrorKind::invalid_argument, where,
              "meta.serialize_file: expected Lua source or a node table");
    sexpr::Options options;
    detail::parse_options(state, detail::arg(args, 2), options, where, name);
    require_write(state, where, name, path);
    std::string out = detail::serialize_value(state, value, options, where, name);
    detail::check_size(out.size(), detail::transfer_limit(state), where, name);
    try {
        sexpr::FileSink sink(path);
        sink.write(out);
        sink.finish();
    } catch (const std::exception& error) {
        raise(ErrorKind::runtime, where, std::string(name) + ": " + error.what());
    }
    return {Value(static_cast<std::int64_t>(out.size()))};
}

// ---------------------------------------------------------------------------
// Loading and running serialized documents
// ---------------------------------------------------------------------------

/// `meta.load_sexpr(document [, format]) -> node`. Validates a serialized
/// document, commits it as the current program and returns its AST.
inline ResultList load_sexpr(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.load_sexpr";
    const auto& text = detail::string_arg(args, 0, where, name);
    const sexpr::Format format = detail::format_arg(args, 1, where, name);
    detail::check_size(text.size(), state.limits().source_bytes, where, name);
    std::string canonical;
    if (format == sexpr::Format::sexpr) {
        canonical.assign(text);
    } else {
        try {
            canonical = sexpr::convert(text, format, sexpr::Format::sexpr, state.limits());
        } catch (const Error& error) {
            raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + error.what());
        }
    }
    const sexpr::EmitResult emitted = sexpr::emit_source(canonical, state.limits());
    if (!emitted.ok)
        raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + emitted.error);
    Value node = detail::ast_table(state, canonical, where, name);
    detail::commit_program(state, canonical, where, name);
    return {node};
}

/// `meta.run_sexpr(document, ...) -> results`. Emits Lua from the document,
/// compiles it through the host loader seam and calls it with the extra
/// arguments.
inline ResultList run_sexpr(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.run_sexpr";
    const auto& text = detail::string_arg(args, 0, where, name);
    detail::check_size(text.size(), state.limits().source_bytes, where, name);
    const sexpr::EmitResult emitted = sexpr::emit_source(text, state.limits());
    if (!emitted.ok)
        raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + emitted.error);
    // A document that emits valid Lua becomes the current program, exactly as
    // `meta.load_sexpr` does; execution failures do not undo the commit.
    detail::commit_program(state, text, where, name);
    const Value chunk = detail::load_source(state, emitted.source, "=(meta.run_sexpr)", "t", where,
                                            name);
    if (chunk.is_nil())
        raise(ErrorKind::compile, where, "meta.run_sexpr: the document did not compile");
    std::vector<Value> call_args;
    call_args.reserve(args.size() > 0 ? args.size() - 1 : 0);
    for (std::size_t index = 1; index < args.size(); ++index) call_args.push_back(args[index]);
    ValueList results = native_seams::call_value(
        state, chunk, std::span<const Value>(call_args.data(), call_args.size()), where);
    return results.to_vector();
}

// ---------------------------------------------------------------------------
// AST rewriting (shared node vocabulary)
// ---------------------------------------------------------------------------

/// `meta.quote(value) -> { __ccamr_quote = true, value = value }`.
inline ResultList rewrite_quote(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.quote";
    Value table = detail::table_new(state, where);
    detail::table_set(state, table, Value(kQuoteField), Value(true), where);
    detail::table_set(state, table, Value("value"), detail::arg(args, 0), where);
    (void)name;
    return {table};
}

/// `meta.unquote(value) -> value`. Unwraps a `meta.quote` table, otherwise
/// returns the argument unchanged.
inline ResultList rewrite_unquote(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.unquote";
    const Value& value = detail::arg(args, 0);
    if (!detail::is_table_value(value)) return {value};
    const Value marker = detail::table_get(state, value, Value(kQuoteField), where);
    if (!marker.truthy()) return {value};
    (void)name;
    return {detail::table_get(state, value, Value("value"), where)};
}

/// `meta.append(node, ...children) -> node`.
inline ResultList rewrite_append(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.append";
    const Value node = detail::node_arg(args, 0, where, name);
    Value children = detail::children_of(state, node, where, name);
    std::int64_t length = detail::table_len(state, children, where);
    for (std::size_t index = 1; index < args.size(); ++index)
        detail::table_set_int(state, children, ++length, args[index], where);
    return {node};
}

/// `meta.insert(node, index, ...children) -> node`.
inline ResultList rewrite_insert(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.insert";
    const Value node = detail::node_arg(args, 0, where, name);
    std::int64_t index = 0;
    if (!tointeger(detail::arg(args, 1), index))
        ccamr::stdlib::detail::type_error(where, name, 2, "number", ccamr::stdlib::detail::arg_type(args, 1));
    Value children = detail::children_of(state, node, where, name);
    const std::int64_t length = detail::table_len(state, children, where);
    if (index < 1 || index > length + 1)
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": index " + std::to_string(index) + " out of range 1.." +
                  std::to_string(length + 1));
    const std::int64_t count = static_cast<std::int64_t>(args.size() > 2 ? args.size() - 2 : 0);
    for (std::int64_t i = length; i >= index; --i)
        detail::table_set_int(state, children, i + count,
                              detail::table_get_int(state, children, i, where), where);
    std::int64_t position = index - 1;
    for (std::size_t i = 2; i < args.size(); ++i)
        detail::table_set_int(state, children, ++position, args[i], where);
    return {node};
}

/// `meta.replace(node, index, ...children) -> node`.
inline ResultList rewrite_replace(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.replace";
    const Value node = detail::node_arg(args, 0, where, name);
    std::int64_t index = 0;
    if (!tointeger(detail::arg(args, 1), index))
        ccamr::stdlib::detail::type_error(where, name, 2, "number", ccamr::stdlib::detail::arg_type(args, 1));
    Value children = detail::children_of(state, node, where, name);
    const std::int64_t length = detail::table_len(state, children, where);
    if (index < 1 || index > length)
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": index " + std::to_string(index) + " out of range 1.." +
                  std::to_string(length));
    if (args.size() <= 2) {
        detail::table_set_int(state, children, index, Value(), where);
        return {node};
    }
    detail::table_set_int(state, children, index, args[2], where);
    for (std::size_t i = 3; i < args.size(); ++i)
        detail::table_set_int(state, children, ++index, args[i], where);
    return {node};
}

/// `meta.splice(node, index, count, ...children) -> node`.
inline ResultList rewrite_splice(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.splice";
    const Value node = detail::node_arg(args, 0, where, name);
    std::int64_t index = 0;
    std::int64_t count = 0;
    if (!tointeger(detail::arg(args, 1), index))
        ccamr::stdlib::detail::type_error(where, name, 2, "number", ccamr::stdlib::detail::arg_type(args, 1));
    if (!tointeger(detail::arg(args, 2), count))
        ccamr::stdlib::detail::type_error(where, name, 3, "number", ccamr::stdlib::detail::arg_type(args, 2));
    Value children = detail::children_of(state, node, where, name);
    const std::int64_t length = detail::table_len(state, children, where);
    if (index < 1 || index > length + 1 || count < 0 || index + count > length + 1)
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": invalid range");
    const std::int64_t added = static_cast<std::int64_t>(args.size() > 3 ? args.size() - 3 : 0);
    const std::int64_t tail = length - (index + count - 1);
    // Move the trailing slice into place (right to left when growing).
    if (added >= count) {
        for (std::int64_t i = tail; i >= 1; --i)
            detail::table_set_int(state, children, index + added + i - 1,
                                  detail::table_get_int(state, children, index + count + i - 1,
                                                        where),
                                  where);
    } else {
        for (std::int64_t i = 1; i <= tail; ++i)
            detail::table_set_int(state, children, index + added + i - 1,
                                  detail::table_get_int(state, children, index + count + i - 1,
                                                        where),
                                  where);
        for (std::int64_t i = length; i > length - (count - added); --i)
            detail::table_set_int(state, children, i, Value(), where);
    }
    std::int64_t position = index - 1;
    for (std::size_t i = 3; i < args.size(); ++i)
        detail::table_set_int(state, children, ++position, args[i], where);
    return {node};
}

// ---------------------------------------------------------------------------
// Procedural macros
// ---------------------------------------------------------------------------

/// `meta.expand_directives([options]) -> count`. For each directive `{!Name}`,
/// looks up a Lua function `prefix .. Name` and calls it as
/// `fn(ast, symtab, directive)`. A returned node table replaces the program; the
/// consumed directive is removed. `options`: `prefix` (string), `strict`
/// (boolean), `max_passes` (integer, default 8). Bounded and deterministic.
inline ResultList expand_directives(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.expand_directives";
    std::string prefix;
    bool strict = false;
    std::int64_t max_passes = 8;
    if (!args.empty() && !args[0].is_nil()) {
        const Value& opts = args[0];
        if (!detail::is_table_value(opts))
            ccamr::stdlib::detail::type_error(where, name, 1, "table", detail::type_of(opts));
        const Value prefix_value = detail::table_get(state, opts, Value("prefix"), where);
        if (!prefix_value.is_nil()) {
            if (!prefix_value.is_string())
                raise(ErrorKind::invalid_argument, where,
                      "meta.expand_directives: option 'prefix' must be a string");
            prefix = *prefix_value.as_string();
            detail::check_size(prefix.size(), 1024, where, name);
        }
        const Value strict_value = detail::table_get(state, opts, Value("strict"), where);
        if (!strict_value.is_nil()) strict = strict_value.truthy();
        const Value passes_value = detail::table_get(state, opts, Value("max_passes"), where);
        if (!passes_value.is_nil()) {
            if (!tointeger(passes_value, max_passes) || max_passes < 0)
                raise(ErrorKind::invalid_argument, where,
                      "meta.expand_directives: option 'max_passes' must be a non-negative integer");
        }
    }
    if (max_passes > 1024) max_passes = 1024;

    std::int64_t expansions = 0;
    for (std::int64_t pass = 0; pass < max_passes; ++pass) {
        const std::string* stored = detail::program(state);
        if (stored == nullptr)
            raise(ErrorKind::invalid_argument, where,
                  "meta.expand_directives: no program has been parsed or loaded");
        const sexpr::EmitResult emitted = sexpr::emit_source(*stored, state.limits());
        if (!emitted.ok)
            raise(ErrorKind::invalid_argument, where,
                  std::string(name) + ": " + emitted.error);
        const Chunk chunk = ccamr::parse(emitted.source, state.limits());
        if (chunk.directives.empty()) break;

        bool consumed = false;
        for (const Directive& directive : chunk.directives) {
            const std::string function_name = prefix + directive.name;
            const Value fn = detail::lookup_function(state, function_name, where, name);
            if (std::string_view(fn.type()) != "function") {
                if (strict)
                    raise(ErrorKind::invalid_argument, where,
                          std::string(name) + ": no macro function '" + function_name +
                              "' for directive '" + directive.name + "'");
                continue;
            }
            const Value ast_node = detail::ast_table(state, *stored, where, name);
            const std::string symbols_text = sexpr::serialize_symbols(chunk);
            const Value symbols_node = detail::ast_table(state, symbols_text, where, name);
            const Value directive_node = detail::directive_table(state, directive, where);
            const std::array<Value, 3> call{{ast_node, symbols_node, directive_node}};
            const ValueList results = native_seams::call_value(
                state, fn, std::span<const Value>(call.data(), call.size()), where);
            if (results.empty()) continue;
            const Value& replacement = results[0];
            if (replacement.is_nil()) {
                // The macro declined: drop the directive so the pass terminates.
                std::string next = detail::tree_to_sexpr(state, ast_node, where, name);
                detail::remove_directive(state, next, directive.name, directive.target, where,
                                         name);
                detail::commit_program(state, next, where, name);
                consumed = true;
                break;
            }
            if (!detail::is_table_value(replacement))
                raise(ErrorKind::invalid_argument, where,
                      std::string(name) + ": macro '" + function_name +
                          "' must return a node table or nil");
            std::string next = detail::tree_to_sexpr(state, replacement, where, name);
            detail::remove_directive(state, next, directive.name, directive.target, where, name);
            detail::commit_program(state, next, where, name);
            ++expansions;
            consumed = true;
            break;
        }
        if (!consumed) break;
    }
    return {Value(expansions)};
}

// ---------------------------------------------------------------------------
// CCAMR libraries
// ---------------------------------------------------------------------------

namespace detail {

inline std::vector<std::string> split_path(std::string_view text) {
    std::vector<std::string> dirs;
    while (!text.empty()) {
        const std::size_t colon = text.find(':');
        const std::string_view part = text.substr(0, colon);
        if (!part.empty()) dirs.emplace_back(part);
        if (colon == std::string_view::npos) break;
        text.remove_prefix(colon + 1);
    }
    return dirs;
}

inline bool valid_module_name(std::string_view name) {
    if (name.empty() || name.size() > 1024) return false;
    if (name.front() == '.' || name.back() == '.') return false;
    for (std::size_t i = 0; i < name.size(); ++i) {
        const char c = name[i];
        if (c == '/' || c == '\\' || c == '\0') return false;
        if (c == '.' && i + 1 < name.size() && name[i + 1] == '.') return false;
    }
    return true;
}

inline std::string module_relative(std::string_view name) {
    std::string out(name);
    for (char& c : out)
        if (c == '.') c = '/';
    return out;
}

inline bool read_file(const std::string& path, std::size_t cap, std::string& out,
                      std::string& error, bool& too_large) {
    too_large = false;
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open '" + path + "'";
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff size = file.tellg();
    if (size < 0) {
        error = "cannot size '" + path + "'";
        return false;
    }
    if (static_cast<std::size_t>(size) > cap) {
        too_large = true;
        error = "file exceeds byte limit";
        return false;
    }
    file.seekg(0, std::ios::beg);
    out.resize(static_cast<std::size_t>(size));
    if (size != 0 && !file.read(&out[0], size)) {
        error = "cannot read '" + path + "'";
        return false;
    }
    return true;
}

inline bool file_exists(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    return static_cast<bool>(file);
}

inline std::string registry_path(const State& state) {
    if (const Value* value = state.find_value(kPathKey))
        if (const std::string* text = value->as_string()) return *text;
    return {};
}

inline std::string effective_path(const State& state) {
    std::string path = registry_path(state);
    if (state.capabilities().env) {
        if (const char* env = std::getenv("CCAMR_PATH")) {
            if (!path.empty()) path += ':';
            path += env;
        }
    }
    return path;
}

inline Value module_lib(State& state, const Value& module, Span where, std::string_view name) {
    if (!is_table_value(module))
        raise(ErrorKind::runtime, where,
              std::string(name) + ": module did not return a table");
    const Value lib = table_get(state, module, Value("lib"), where);
    if (is_table_value(lib)) return lib;
    return module;
}

inline Value run_loaded(State& state, const Value& chunk, Span where, std::string_view name) {
    if (std::string_view(chunk.type()) != "function")
        raise(ErrorKind::runtime, where,
              std::string(name) + ": module did not produce a callable chunk");
    const ValueList results = native_seams::call_value(state, chunk, {}, where);
    if (results.empty())
        raise(ErrorKind::runtime, where,
              std::string(name) + ": module returned no value");
    return results[0];
}

}  // namespace detail

/// `meta.library_path() -> string`. The effective colon-separated CCAMR path.
inline ResultList library_path(State& state, std::span<const Value> args, Span where) {
    (void)args;
    (void)where;
    return {Value(detail::effective_path(state))};
}

/// `meta.set_library_path(path) -> string`. Stores the per-state path.
inline ResultList set_library_path(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.set_library_path";
    const auto& path = detail::string_arg(args, 0, where, name);
    detail::check_size(path.size(), 65536, where, name);
    if (!state.register_value(kPathKey, Value(path)))
        raise(ErrorKind::limit, where,
              "meta.set_library_path: cannot store the path (registry limit)");
    return {Value(path)};
}

/// `meta.load_library(name) -> table`. Searches the CCAMR path for `name.lua`,
/// `name.luac` or `name.so` and returns the module's `lib` table.
inline ResultList load_library(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "meta.load_library";
    require_modules(state, where, name);
    const auto& module = detail::string_arg(args, 0, where, name);
    if (!detail::valid_module_name(module))
        raise(ErrorKind::invalid_argument, where,
              "meta.load_library: invalid module name '" + module + "'");
    const std::string relative = detail::module_relative(module);
    const std::vector<std::string> dirs = detail::split_path(detail::effective_path(state));
    if (dirs.empty())
        raise(ErrorKind::invalid_argument, where,
              "meta.load_library: the CCAMR path is empty (set __ccamr.meta.path or CCAMR_PATH)");

    const std::size_t cap = detail::transfer_limit(state);
    std::string searched;
    for (const std::string& dir : dirs) {
        for (const char* extension : {".lua", ".luac", ".so"}) {
            std::string path = dir;
            if (!path.empty() && path.back() != '/') path += '/';
            path += relative;
            path += extension;
            if (!searched.empty()) searched += ", ";
            searched += path;
            if (!ccamr::stdlib::detail::under_any(state.capabilities().read_roots, path)) continue;

            if (std::string_view(extension) == ".so") {
                // Native modules are not source: check existence directly rather
                // than reading the (potentially large) binary through the
                // source-byte cap.
                if (!detail::file_exists(path)) continue;
                require_read(state, where, name, path);
                if (!state.capabilities().native_modules)
                    raise(ErrorKind::unsupported, where,
                          "meta.load_library: native module capability denied by host policy");
                const NativeMultiFn* loader = state.find_multi_function(kNativeLibrary);
                if (loader == nullptr)
                    native_seams::unsupported(
                        where, name,
                        "no native library adapter is installed (register the "
                        "'__ccamr.meta.native_library' multi seam)");
                const std::array<Value, 1> call{{Value(path)}};
                const ValueList results =
                    (*loader)(state, std::span<const Value>(call.data(), call.size()), where);
                if (results.empty())
                    raise(ErrorKind::runtime, where,
                          "meta.load_library: native library returned no value");
                return {detail::module_lib(state, results[0], where, name)};
            }

            if (!detail::file_exists(path)) continue;
            require_read(state, where, name, path);

            if (std::string_view(extension) == ".luac") {
                const Value chunk = detail::load_file(state, path, "bt", where, name);
                if (chunk.is_nil())
                    raise(ErrorKind::compile, where,
                          "meta.load_library: module '" + path + "' did not compile");
                return {detail::module_lib(state, detail::run_loaded(state, chunk, where, name),
                                           where, name)};
            }

            std::string source;
            std::string error;
            bool too_large = false;
            if (!detail::read_file(path, cap, source, error, too_large)) {
                if (too_large)
                    raise(ErrorKind::limit, where,
                          std::string(name) + ": module '" + path + "' exceeds the byte limit");
                continue;
            }

            const std::string chunkname = "@" + path;
            const Value chunk =
                detail::load_source(state, std::move(source), chunkname, "t", where, name);
            if (chunk.is_nil())
                raise(ErrorKind::compile, where,
                      "meta.load_library: module '" + path + "' did not compile");
            return {detail::module_lib(state, detail::run_loaded(state, chunk, where, name), where,
                                       name)};
        }
    }
    raise(ErrorKind::invalid_argument, where,
          "meta.load_library: module '" + module + "' not found; searched " + searched);
}

/// `meta.ppx(...)` delegates to `ccamr::stdlib::ppx::rewrite`.
inline ResultList ppx(State& state, std::span<const Value> args, Span where) {
    return ppx::rewrite(state, args, where);
}

// ---------------------------------------------------------------------------
// Dispatch and registration
// ---------------------------------------------------------------------------

namespace detail {

using ResultFn = ResultList (*)(State&, std::span<const Value>, Span);

inline constexpr ResultFn kDispatch[] = {
    // The primary surface.
    lex,         parse,        serialize,       serialize_file, load_sexpr,
    run_sexpr,   directives,   ast,             symbols,        symbols,  // symtab alias
    load_library, library_path, set_library_path, ppx,          expand_directives,
    set_ast,
    // The nested `meta.rewrite.*` spelling.
    rewrite_quote, rewrite_unquote, rewrite_splice, rewrite_append, rewrite_replace,
    rewrite_insert,
    // The flat `meta.*` aliases (same implementations).
    rewrite_quote, rewrite_unquote, rewrite_splice, rewrite_append, rewrite_replace,
    rewrite_insert,
};

template <ResultFn Function>
Value first_result(State& state, std::span<const Value> args, Span where) {
    return Function(state, args, where).front();
}

template <ResultFn Function>
ValueList all_results(State& state, std::span<const Value> args, Span where) {
    return ValueList(Function(state, args, where));
}

template <std::size_t Index>
Value adapter(State& state, std::span<const Value> args, Span where) {
    return first_result<kDispatch[Index]>(state, args, where);
}

template <std::size_t Index>
ValueList multi_adapter(State& state, std::span<const Value> args, Span where) {
    return all_results<kDispatch[Index]>(state, args, where);
}

template <std::size_t... Index>
constexpr std::array<NativeFn, sizeof...(Index)> make_adapters(std::index_sequence<Index...>) {
    return {{&adapter<Index>...}};
}

template <std::size_t... Index>
constexpr std::array<NativeMultiFn, sizeof...(Index)> make_multi_adapters(std::index_sequence<Index...>) {
    return {{&multi_adapter<Index>...}};
}

inline constexpr std::size_t function_count = sizeof(kDispatch) / sizeof(kDispatch[0]);
inline constexpr auto kAdapters = make_adapters(std::make_index_sequence<function_count>{});
inline constexpr auto kMultiAdapters =
    make_multi_adapters(std::make_index_sequence<function_count>{});

}  // namespace detail

/// Every implemented function name, in Lua's own naming. `meta.rewrite.*` is
/// the canonical nested spelling; the flat `meta.*` aliases are registered too
/// so callers that build names dynamically do not have to know the layout.
inline constexpr std::string_view kNames[] = {
    "meta.lex",           "meta.parse",           "meta.serialize",
    "meta.serialize_file", "meta.load_sexpr",     "meta.run_sexpr",
    "meta.directives",    "meta.ast",             "meta.symbols",
    "meta.symtab",        "meta.load_library",    "meta.library_path",
    "meta.set_library_path", "meta.ppx",          "meta.expand_directives",
    "meta.set_ast",       "meta.rewrite.quote",   "meta.rewrite.unquote",
    "meta.rewrite.splice", "meta.rewrite.append", "meta.rewrite.replace",
    "meta.rewrite.insert", "meta.quote",          "meta.unquote",
    "meta.splice",        "meta.append",          "meta.replace",
    "meta.insert",
};

static_assert(sizeof(kNames) / sizeof(kNames[0]) == detail::function_count,
              "kNames must list exactly the dispatched meta functions");

/// Full result list for one `meta.*` call. Returns false when `name` is not a
/// `meta` function.
inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    for (std::size_t index = 0; index < detail::function_count; ++index) {
        if (name != kNames[index]) continue;
        out = detail::kDispatch[index](state, args, where);
        return true;
    }
    return false;
}

/// Registers the `meta` library in `state`. Returns the number of names added.
inline std::size_t register_library(State& state) {
    std::size_t added = 0;
    for (std::size_t index = 0; index < detail::function_count; ++index) {
        if (state.register_function(kNames[index], detail::kAdapters[index])) ++added;
        state.register_multi_function(kNames[index], detail::kMultiAdapters[index]);
    }
    return added;
}

}  // namespace ccamr::stdlib::meta
