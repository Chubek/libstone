#pragma once
/// @file stdlib_ppx.hpp
/// @implstring CCAMR `ppx` standard library: the in-process half of a PPX-style
/// preprocessor pipeline, plus authoring helpers so a CCAMR/Lua program can act
/// as a transform itself.
///
/// `ppx.rewrite(sexpr, executable, ...args)` is the out-of-process analogue of
/// the in-place `meta.rewrite` editing API: it validates the serialized AST it
/// was given, hands the *whole argument list* to one explicitly registered host
/// seam (`__ccamr.host.ppx.process`, a multi-result native), and validates what
/// comes back before returning it. Installed headers never spawn a process: the
/// seam is a capability-gated indirection, absent in every consumer state, so
/// `ppx.rewrite` raises `ErrorKind::unsupported` unless an embedder (or the
/// development-only `tools/ppx_process.hpp`) installs it. Process spawning,
/// argv construction, timeouts and descriptor cleanup live only there.
///
/// Authoring helpers operate on the serialized S-expression forms produced by
/// `ast_sexpr.hpp` (`ccamr::sexpr::serialize`) and use one node vocabulary:
///
///   node    = { tag = "block", children = { child, ... } }   (Lua table)
///   child   = node | atom string
///   atom    = a bare serialized token ("integer", "+%", "42", ...)
///   @string = { tag = "@string", children = { bytes } }      (quoted atom)
///
/// `ppx.parse` / `ppx.emit` round-trip that vocabulary, `ppx.walk`,
/// `ppx.transform` and `ppx.find` traverse it, and `ppx.node` / `ppx.tag` /
/// `ppx.children` build and inspect it. The same vocabulary is what
/// `meta.ast()` / `meta.rewrite.*` edit in place, so a transform written for
/// `ppx` can be moved in-process (and back) without rewriting its logic.
///
/// S-expression -> Lua source emission is `ccamr::sexpr::emit_source`'s job and
/// is reached through the `__ccamr.sexpr.emit_source` seam (single-result
/// native) so this header keeps compiling and stays header-only while that
/// frontend API lands. `ppx.from_source` uses the already-declared
/// `ccamr::sexpr::serialize` directly. Other serialized formats (JSON, YAML,
/// BSON) are owned by the meta format API; asking for one raises `unsupported`
/// rather than pretending. Every transfer, node count, depth and traversal is
/// bounded by the state's `Limits`/host byte ceiling, and every failure is an
/// explicit `Error` with a stable message.
#include "ast_sexpr.hpp"
#include "host_policy.hpp"
#include "stdlib.hpp"
#include "stdlib_table.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ccamr::stdlib::ppx {

using ResultList = std::vector<Value>;

/// Host process seam: multi-result native `(sexpr, executable, ...args)` that
/// returns exactly one validated-or-not string. Registered by an embedder that
/// accepts the process capability; never by an installed library.
inline constexpr const char* kProcess = "__ccamr.host.ppx.process";
/// S-expression -> Lua source seam: single-result native `(sexpr) -> source`,
/// backed by `ccamr::sexpr::emit_source`. Optional.
inline constexpr const char* kEmitSource = "__ccamr.sexpr.emit_source";
/// Tag of a quoted string atom in the shared node vocabulary.
inline constexpr std::string_view kStringTag = "@string";
/// Root tags a serialized chunk or block may have.
inline constexpr std::string_view kChunkTag = "chunk";
inline constexpr std::string_view kBlockTag = "block";

namespace detail {

namespace lua = ccamr::stdlib::detail;

inline const Value& arg(std::span<const Value> args, std::size_t index) noexcept {
    return index < args.size() ? args[index] : kNil;
}

inline std::string_view type_of(const Value& value) noexcept { return value.type(); }

inline const std::string& string_arg(std::span<const Value> args, std::size_t index,
                                     Span where, std::string_view name) {
    if (index < args.size()) {
        if (const auto* text = args[index].as_string()) return *text;
    }
    lua::type_error(where, name, index + 1, "string", lua::arg_type(args, index));
}

inline std::size_t transfer_limit(const State& state) noexcept {
    const std::size_t host = std::max(std::size_t{1}, state.capabilities().max_bytes);
    return std::min(state.limits().source_bytes, host);
}

inline void check_size(std::size_t size, std::size_t limit, Span where,
                       std::string_view name) {
    if (size > limit)
        raise(ErrorKind::limit, where, std::string(name) + ": byte limit exceeded");
}

inline void tick(State& state, Span where) {
    if (const NativeFn* charge = state.find_function("__ccamr.native.tick"))
        (void)(*charge)(state, {}, where);
}

// --- serialized-format selection -------------------------------------------
//
// `ast_sexpr.hpp` is the S-expression serializer. JSON/YAML/BSON are the meta
// worker's format API; until it is reachable from this header they are refused
// explicitly instead of being silently treated as S-expressions.
enum class Format { sexpr };

inline Format format_arg(std::span<const Value> args, std::size_t index, Span where,
                         std::string_view name) {
    if (index >= args.size() || args[index].is_nil()) return Format::sexpr;
    const auto& text = string_arg(args, index, where, name);
    if (text == "sexpr") return Format::sexpr;
    native_seams::unsupported(where, name,
                              "serialized format '" + text +
                                  "' is not available; only 'sexpr' is implemented");
}

// --- shared node tree -------------------------------------------------------

struct Item {
    static constexpr std::size_t none = static_cast<std::size_t>(-1);
    std::string atom;               ///< valid when `child == none`
    std::size_t child = none;       ///< index into `Tree::nodes`
    bool quoted = false;            ///< atom came from a quoted token
};

struct Node {
    std::string tag;
    std::vector<Item> children;
};

struct Tree {
    std::vector<Node> nodes;
    std::size_t root = 0;
};

inline bool is_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool valid_token(std::string_view text) noexcept {
    if (text.empty()) return false;
    for (char c : text) {
        if (is_space(c) || c == '(' || c == ')' || c == '"') return false;
    }
    return true;
}

/// Bounded reader for the serialized S-expression form. Iterative, so hostile
/// nesting cannot exhaust the C++ stack; depth is capped by `Limits::nesting`
/// and node count by `Limits::tokens`.
class Reader {
public:
    Reader(std::string_view text, const Limits& limits) : text_(text), limits_(limits) {}

    bool parse(Tree& tree, std::string& error) {
        std::vector<std::size_t> open;
        std::size_t root = Item::none;
        for (;;) {
            while (index_ < text_.size() && is_space(text_[index_])) ++index_;
            if (index_ >= text_.size()) break;
            const char c = text_[index_];
            if (c == '(') {
                ++index_;
                std::string tag;
                if (!read_bare(tag)) {
                    error = "expected a node tag after '(' at byte " + std::to_string(index_);
                    return false;
                }
                if (!valid_token(tag)) {
                    error = "invalid node tag '" + tag + "'";
                    return false;
                }
                if (tree.nodes.size() >= limits_.tokens) {
                    error = "node budget exceeded (limit " + std::to_string(limits_.tokens) + ")";
                    return false;
                }
                if (open.size() >= limits_.nesting) {
                    error = "nesting limit exceeded (limit " + std::to_string(limits_.nesting) + ")";
                    return false;
                }
                tree.nodes.push_back(Node{std::move(tag), {}});
                const std::size_t self = tree.nodes.size() - 1;
                if (!open.empty()) {
                    Item link;
                    link.child = self;
                    tree.nodes[open.back()].children.push_back(std::move(link));
                }
                open.push_back(self);
                continue;
            }
            if (c == ')') {
                if (open.empty()) {
                    error = "unbalanced ')' at byte " + std::to_string(index_);
                    return false;
                }
                const std::size_t closed = open.back();
                open.pop_back();
                ++index_;
                if (open.empty()) {
                    if (root != Item::none) {
                        error = "more than one top-level node";
                        return false;
                    }
                    root = closed;
                }
                continue;
            }
            if (open.empty()) {
                error = "atom outside any node at byte " + std::to_string(index_);
                return false;
            }
            Item item;
            if (c == '"') {
                if (!read_quoted(item.atom, error)) return false;
                item.quoted = true;
            } else {
                if (!read_bare(item.atom)) {
                    error = "empty atom at byte " + std::to_string(index_);
                    return false;
                }
                if (!valid_token(item.atom)) {
                    error = "invalid atom '" + item.atom + "'";
                    return false;
                }
            }
            tree.nodes[open.back()].children.push_back(std::move(item));
        }
        if (!open.empty()) {
            error = "unterminated node";
            return false;
        }
        if (root == Item::none) {
            error = "no node found";
            return false;
        }
        tree.root = root;
        return true;
    }

private:
    bool read_bare(std::string& out) {
        const std::size_t begin = index_;
        while (index_ < text_.size()) {
            const char c = text_[index_];
            if (is_space(c) || c == '(' || c == ')' || c == '"') break;
            ++index_;
        }
        out.assign(text_.data() + begin, index_ - begin);
        return !out.empty();
    }

    bool read_quoted(std::string& out, std::string& error) {
        ++index_;  // opening quote
        out.clear();
        while (index_ < text_.size()) {
            const char c = text_[index_++];
            if (c == '"') return true;
            if (c != '\\') {
                if (out.size() >= limits_.string_bytes) {
                    error = "quoted atom exceeds Limits::string_bytes";
                    return false;
                }
                out.push_back(c);
                continue;
            }
            if (index_ >= text_.size()) break;
            const char escape = text_[index_++];
            switch (escape) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'x': {
                if (index_ + 2 > text_.size()) {
                    error = "truncated \\x escape in quoted atom";
                    return false;
                }
                const int high = hex_digit(text_[index_]);
                const int low = hex_digit(text_[index_ + 1]);
                if (high < 0 || low < 0) {
                    error = "bad \\x escape in quoted atom";
                    return false;
                }
                out.push_back(static_cast<char>((high << 4) | low));
                index_ += 2;
                break;
            }
            default:
                error = std::string("unsupported escape '\\") + escape +
                        "' in quoted atom (the serializer emits only \\\" \\\\ \\n \\r \\t \\xNN)";
                return false;
            }
            if (out.size() > limits_.string_bytes) {
                error = "quoted atom exceeds Limits::string_bytes";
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
};

/// Emits one node. `@string` is the only tag with special meaning: it must hold
/// exactly one atom, which is re-escaped exactly like `ast_sexpr.hpp` does.
inline bool write_node(const Tree& tree, std::size_t index, std::string& out,
                       std::size_t depth, const Limits& limits, std::string& error) {
    if (depth > limits.nesting) {
        error = "nesting limit exceeded";
        return false;
    }
    if (out.size() > limits.source_bytes) {
        error = "byte limit exceeded";
        return false;
    }
    const Node& node = tree.nodes[index];
    if (node.tag == kStringTag) {
        if (node.children.size() != 1 || node.children[0].child != Item::none) {
            error = "'@string' needs exactly one atom child";
            return false;
        }
        out += ast_detail::escape_string(node.children[0].atom);
        return true;
    }
    if (!valid_token(node.tag)) {
        error = "invalid node tag '" + node.tag + "'";
        return false;
    }
    out += '(';
    out += node.tag;
    for (const Item& item : node.children) {
        if (out.size() > limits.source_bytes) {
            error = "byte limit exceeded";
            return false;
        }
        out += ' ';
        if (item.child != Item::none) {
            if (!write_node(tree, item.child, out, depth + 1, limits, error)) return false;
            continue;
        }
        if (item.quoted) {
            out += ast_detail::escape_string(item.atom);
            continue;
        }
        if (!valid_token(item.atom)) {
            error = "invalid atom '" + item.atom + "'";
            return false;
        }
        out += item.atom;
    }
    out += ')';
    return true;
}

// --- Lua <-> tree conversion ------------------------------------------------

inline Value to_lua(State& state, const Tree& tree, std::size_t index, Span where) {
    const Value table = lua::table_new(state, where);
    lua::table_set(state, table, Value("tag"), Value(tree.nodes[index].tag), where);
    const Value children = lua::table_new(state, where);
    std::int64_t position = 0;
    for (const Item& item : tree.nodes[index].children) {
        ++position;
        Value child;
        if (item.child != Item::none) {
            child = to_lua(state, tree, item.child, where);
        } else if (item.quoted) {
            // Quoted atoms become the '@string' node so the distinction
            // between `foo` and `"foo"` survives a Lua round trip.
            child = lua::table_new(state, where);
            lua::table_set(state, child, Value("tag"), Value(kStringTag), where);
            const Value bytes = lua::table_new(state, where);
            lua::table_set_int(state, bytes, 1, Value(item.atom), where);
            lua::table_set(state, child, Value("children"), bytes, where);
        } else {
            child = Value(item.atom);
        }
        lua::table_set_int(state, children, position, child, where);
    }
    lua::table_set(state, table, Value("children"), children, where);
    return table;
}

inline bool from_lua(State& state, const Value& value, Tree& tree, std::size_t& index,
                     std::size_t depth, Span where, std::string_view name,
                     std::string& error) {
    if (depth > state.limits().nesting) {
        error = "nesting limit exceeded";
        return false;
    }
    if (tree.nodes.size() >= state.limits().tokens) {
        error = "node budget exceeded";
        return false;
    }
    if (type_of(value) != "table") {
        error = std::string("a node must be a table, got ") + std::string(type_of(value));
        return false;
    }
    const Value tag_value = lua::table_get(state, value, Value("tag"), where);
    const std::string* tag = tag_value.as_string();
    if (tag == nullptr) {
        error = "node field 'tag' must be a string";
        return false;
    }
    tree.nodes.push_back(Node{*tag, {}});
    const std::size_t self = tree.nodes.size() - 1;
    index = self;

    const Value children = lua::table_get(state, value, Value("children"), where);
    if (children.is_nil()) return true;
    if (type_of(children) != "table") {
        error = "node field 'children' must be a table";
        return false;
    }
    const std::int64_t length = lua::table_len(state, children, where);
    if (length < 0) {
        error = "node field 'children' has a negative length";
        return false;
    }
    for (std::int64_t position = 1; position <= length; ++position) {
        const Value child = lua::table_get_int(state, children, position, where);
        Item item;
        if (child.is_string()) {
            item.atom = *child.as_string();
            if (item.atom.size() > state.limits().string_bytes) {
                error = "atom exceeds Limits::string_bytes";
                return false;
            }
        } else if (type_of(child) == "table") {
            std::size_t child_index = 0;
            if (!from_lua(state, child, tree, child_index, depth + 1, where, name, error))
                return false;
            item.child = child_index;
        } else {
            error = std::string("child must be a node table or an atom string, got ") +
                    std::string(type_of(child));
            return false;
        }
        tree.nodes[self].children.push_back(std::move(item));
    }
    return true;
}

inline Tree tree_of(State& state, const Value& value, Span where, std::string_view name) {
    Tree tree;
    std::size_t root = 0;
    std::string error;
    if (!from_lua(state, value, tree, root, 0, where, name, error))
        raise(ErrorKind::invalid_argument, where, std::string(name) + ": " + error);
    tree.root = root;
    return tree;
}

// --- validation -------------------------------------------------------------

struct Check {
    bool ok = false;
    std::string error;
    std::string source;  ///< set when the emit seam accepted the tree
};

/// Structural validation of one serialized AST, plus grammar validation through
/// the optional `__ccamr.sexpr.emit_source` seam. Never throws for bad input;
/// the caller decides whether a failed check is an error or a `false` result.
inline Check inspect(State& state, std::string_view text, Span where) {
    Check check;
    if (text.size() > state.limits().source_bytes) {
        check.error = "byte limit exceeded";
        return check;
    }
    Tree tree;
    Reader reader(text, state.limits());
    if (!reader.parse(tree, check.error)) return check;
    const std::string& root = tree.nodes[tree.root].tag;
    if (root != kChunkTag && root != kBlockTag) {
        check.error = "root node must be 'chunk' or 'block', got '" + root + "'";
        return check;
    }
    if (const NativeFn* emit = state.find_function(kEmitSource)) {
        const std::array<Value, 1> call{{Value(text)}};
        try {
            const Value source =
                (*emit)(state, std::span<const Value>(call.data(), call.size()), where);
            if (!source.is_string()) {
                check.error = "source emitter must return a string";
                return check;
            }
            check.source = *source.as_string();
        } catch (const Error& error) {
            check.error = error.what();
            return check;
        }
    }
    check.ok = true;
    return check;
}

inline void validate_argv(const State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.rewrite";
    (void)string_arg(args, 1, where, name);
    check_size(args.size(), state.limits().stack, where, name);
    const std::size_t limit = std::max(std::size_t{1}, state.capabilities().max_bytes);
    std::size_t remaining = limit;
    for (std::size_t index = 1; index < args.size(); ++index) {
        const auto& text = string_arg(args, index, where, name);
        if (text.find('\0') != std::string::npos || (index == 1 && text.empty()))
            raise(ErrorKind::invalid_argument, where,
                  "ppx.rewrite: executable must be nonempty and argv must not contain NUL");
        // Count each terminator as well so empty arguments consume the budget.
        if (text.size() >= remaining)
            raise(ErrorKind::limit, where, "ppx.rewrite: argv byte limit exceeded");
        remaining -= text.size() + 1;
    }
}

// --- Lua-tree traversal (authoring helpers) ---------------------------------

inline const Value& node_table_arg(std::span<const Value> args, std::size_t index, Span where,
                                   std::string_view name) {
    const Value& value = arg(args, index);
    if (type_of(value) != "table") lua::type_error(where, name, index + 1, "table", type_of(value));
    return value;
}

inline const Value& function_arg(std::span<const Value> args, std::size_t index, Span where,
                                 std::string_view name) {
    const Value& value = arg(args, index);
    if (type_of(value) != "function")
        lua::type_error(where, name, index + 1, "function", type_of(value));
    return value;
}

inline Value children_of(State& state, const Value& node, Span where, std::string_view name) {
    const Value children = lua::table_get(state, node, Value("children"), where);
    if (children.is_nil()) return lua::table_new(state, where);
    if (type_of(children) != "table")
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": node field 'children' must be a table");
    return children;
}

/// Non-allocating read used by traversals: leaves cost no table.
inline bool children_maybe(State& state, const Value& node, Value& out, Span where,
                           std::string_view name) {
    out = lua::table_get(state, node, Value("children"), where);
    if (out.is_nil()) return false;
    if (type_of(out) != "table")
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": node field 'children' must be a table");
    return true;
}

inline void walk_node(State& state, const Value& fn, const Value& node, std::size_t depth,
                      std::size_t& budget, std::size_t& count, Span where,
                      std::string_view name) {
    if (depth > state.limits().nesting)
        raise(ErrorKind::limit, where, std::string(name) + ": nesting limit exceeded");
    if (budget == 0)
        raise(ErrorKind::limit, where, std::string(name) + ": node budget exceeded");
    --budget;
    ++count;
    tick(state, where);
    const std::array<Value, 1> call{{node}};
    (void)native_seams::call_value(state, fn, std::span<const Value>(call.data(), call.size()),
                                   where);
    const Value children = children_of(state, node, where, name);
    const std::int64_t length = lua::table_len(state, children, where);
    for (std::int64_t position = 1; position <= length; ++position) {
        const Value child = lua::table_get_int(state, children, position, where);
        if (type_of(child) == "table")
            walk_node(state, fn, child, depth + 1, budget, count, where, name);
    }
}

inline Value transform_node(State& state, const Value& fn, const Value& node,
                            std::size_t depth, std::size_t& budget, Span where,
                            std::string_view name) {
    if (depth > state.limits().nesting)
        raise(ErrorKind::limit, where, std::string(name) + ": nesting limit exceeded");
    if (budget == 0)
        raise(ErrorKind::limit, where, std::string(name) + ": node budget exceeded");
    --budget;
    tick(state, where);

    const Value tag = lua::table_get(state, node, Value("tag"), where);
    if (!tag.is_string())
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": node field 'tag' must be a string");
    const Value source_children = children_of(state, node, where, name);
    const std::int64_t length = lua::table_len(state, source_children, where);
    const Value children = lua::table_new(state, where);
    for (std::int64_t position = 1; position <= length; ++position) {
        Value child = lua::table_get_int(state, source_children, position, where);
        if (type_of(child) == "table")
            child = transform_node(state, fn, child, depth + 1, budget, where, name);
        lua::table_set_int(state, children, position, child, where);
    }

    const Value rebuilt = lua::table_new(state, where);
    lua::table_set(state, rebuilt, Value("tag"), tag, where);
    lua::table_set(state, rebuilt, Value("children"), children, where);

    const std::array<Value, 1> call{{rebuilt}};
    const ValueList results =
        native_seams::call_value(state, fn, std::span<const Value>(call.data(), call.size()),
                                 where);
    if (results.empty()) return rebuilt;
    const Value& replacement = results[0];
    if (replacement.is_nil()) return rebuilt;
    if (type_of(replacement) != "table")
        raise(ErrorKind::invalid_argument, where,
              std::string(name) + ": callback must return a node table or nil");
    return replacement;
}

inline bool find_node(State& state, const Value& node, std::string_view tag,
                      std::size_t depth, std::size_t& budget, Value& out, Span where,
                      std::string_view name) {
    if (depth > state.limits().nesting)
        raise(ErrorKind::limit, where, std::string(name) + ": nesting limit exceeded");
    if (budget == 0)
        raise(ErrorKind::limit, where, std::string(name) + ": node budget exceeded");
    --budget;
    const Value own = lua::table_get(state, node, Value("tag"), where);
    if (own.is_string() && *own.as_string() == tag) {
        out = node;
        return true;
    }
    const Value children = children_of(state, node, where, name);
    const std::int64_t length = lua::table_len(state, children, where);
    for (std::int64_t position = 1; position <= length; ++position) {
        const Value child = lua::table_get_int(state, children, position, where);
        if (type_of(child) != "table") continue;
        if (find_node(state, child, tag, depth + 1, budget, out, where, name)) return true;
    }
    return false;
}

}  // namespace detail

// --- library functions ------------------------------------------------------

/// `rewrite(sexpr, executable, ...args) -> sexpr`. Validates the input AST,
/// runs the host-selected PPX executable through `kProcess`, and validates the
/// result. Requires the `process` capability *and* an installed adapter.
inline ResultList rewrite(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.rewrite";
    require_host_policy(state, where, name);
    require_process(state, where, name);
    const NativeMultiFn* process = state.find_multi_function(kProcess);
    if (process == nullptr)
        native_seams::unsupported(
            where, name,
            "no host process adapter is installed (register the '__ccamr.host.ppx.process' "
            "multi seam); installed headers never spawn processes");

    const auto& input = detail::string_arg(args, 0, where, name);
    const std::size_t limit = detail::transfer_limit(state);
    detail::check_size(input.size(), limit, where, name);
    if (input.find('\0') != std::string::npos)
        raise(ErrorKind::invalid_argument, where, "ppx.rewrite: input AST must not contain NUL");
    detail::validate_argv(state, args, where);
    const detail::Check in = detail::inspect(state, input, where);
    if (!in.ok)
        raise(ErrorKind::invalid_argument, where, "ppx.rewrite: invalid input AST: " + in.error);

    ValueList output = (*process)(state, args, where);
    if (output.size() != 1 || !output[0].is_string())
        raise(ErrorKind::runtime, where,
              "ppx.rewrite: host process adapter must return one string");
    const std::string& text = *output[0].as_string();
    detail::check_size(text.size(), limit, where, name);
    const detail::Check out = detail::inspect(state, text, where);
    if (!out.ok)
        raise(ErrorKind::runtime, where, "ppx.rewrite: invalid output AST: " + out.error);
    return output.to_vector();
}

/// `validate(sexpr [, format]) -> true | false, diagnostic`.
inline ResultList validate(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.validate";
    (void)detail::format_arg(args, 1, where, name);
    detail::Check check =
        detail::inspect(state, detail::string_arg(args, 0, where, name), where);
    if (!check.ok) return {Value(false), Value(std::move(check.error))};
    return {Value(true)};
}

/// `parse(sexpr [, format]) -> node`. Permissive: any well-formed node tree is
/// accepted, so fragments can be built and edited before `emit`.
inline ResultList parse(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.parse";
    (void)detail::format_arg(args, 1, where, name);
    const auto& text = detail::string_arg(args, 0, where, name);
    detail::check_size(text.size(), state.limits().source_bytes, where, name);
    detail::Tree tree;
    detail::Reader reader(text, state.limits());
    std::string error;
    if (!reader.parse(tree, error))
        raise(ErrorKind::invalid_argument, where, "ppx.parse: " + error);
    return {detail::to_lua(state, tree, tree.root, where)};
}

/// `emit(node [, format]) -> sexpr`. Rejects malformed node tables explicitly.
inline ResultList emit(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.emit";
    (void)detail::format_arg(args, 1, where, name);
    const detail::Tree tree =
        detail::tree_of(state, detail::node_table_arg(args, 0, where, name), where, name);
    std::string out;
    std::string error;
    if (!detail::write_node(tree, tree.root, out, 0, state.limits(), error))
        raise(ErrorKind::invalid_argument, where, "ppx.emit: " + error);
    detail::check_size(out.size(), state.limits().source_bytes, where, name);
    return {Value(std::move(out))};
}

/// `walk(node, fn) -> count`. Pre-order visit; `fn(node)` results are ignored.
inline ResultList walk(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.walk";
    const Value& node = detail::node_table_arg(args, 0, where, name);
    const Value& fn = detail::function_arg(args, 1, where, name);
    std::size_t budget = state.limits().tokens;
    std::size_t count = 0;
    detail::walk_node(state, fn, node, 0, budget, count, where, name);
    return {Value(static_cast<std::int64_t>(count))};
}

/// `transform(node, fn) -> node`. Bottom-up: children are transformed first,
/// then `fn(node)` may return a replacement node (or nil to keep the original).
inline ResultList transform(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.transform";
    const Value& node = detail::node_table_arg(args, 0, where, name);
    const Value& fn = detail::function_arg(args, 1, where, name);
    std::size_t budget = state.limits().tokens;
    return {detail::transform_node(state, fn, node, 0, budget, where, name)};
}

/// `find(node, tag) -> node | nil`. First pre-order node with that tag.
inline ResultList find(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.find";
    const Value& node = detail::node_table_arg(args, 0, where, name);
    const auto& tag = detail::string_arg(args, 1, where, name);
    std::size_t budget = state.limits().tokens;
    Value found;
    if (!detail::find_node(state, node, tag, 0, budget, found, where, name)) return {Value()};
    return {found};
}

/// `node(tag, ...) -> node`. Children are node tables or atom strings; a quoted
/// string atom is `node("@string", bytes)`.
inline ResultList make_node(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.node";
    const auto& tag = detail::string_arg(args, 0, where, name);
    if (!detail::valid_token(tag))
        raise(ErrorKind::invalid_argument, where, "ppx.node: invalid tag '" + tag + "'");
    const bool string_node = tag == kStringTag;
    if (string_node && (args.size() != 2 || !args[1].is_string()))
        raise(ErrorKind::invalid_argument, where,
              "ppx.node: '@string' needs exactly one string child");
    const Value table = detail::lua::table_new(state, where);
    detail::lua::table_set(state, table, Value("tag"), Value(tag), where);
    const Value children = detail::lua::table_new(state, where);
    std::int64_t position = 0;
    for (std::size_t index = 1; index < args.size(); ++index) {
        const Value& child = args[index];
        if (child.is_string()) {
            // '@string' carries arbitrary bytes; every other atom is a bare
            // token, so whitespace/parentheses/quotes would break the form.
            if (!string_node && !detail::valid_token(*child.as_string()))
                raise(ErrorKind::invalid_argument, where,
                      "ppx.node: atom '" + *child.as_string() +
                          "' contains whitespace, parentheses or a quote; use '@string'");
        } else if (detail::type_of(child) != "table") {
            raise(ErrorKind::invalid_argument, where,
                  std::string("ppx.node: children must be node tables or atom strings, got ") +
                      std::string(detail::type_of(child)));
        }
        ++position;
        detail::lua::table_set_int(state, children, position, child, where);
    }
    detail::lua::table_set(state, table, Value("children"), children, where);
    return {table};
}

/// `tag(node) -> string`.
inline ResultList tag(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.tag";
    const Value& node = detail::node_table_arg(args, 0, where, name);
    const Value own = detail::lua::table_get(state, node, Value("tag"), where);
    if (!own.is_string())
        raise(ErrorKind::invalid_argument, where, "ppx.tag: node field 'tag' must be a string");
    return {own};
}

/// `children(node) -> table`. The node's own children table (empty when absent).
inline ResultList children(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.children";
    const Value& node = detail::node_table_arg(args, 0, where, name);
    return {detail::children_of(state, node, where, name)};
}

/// `to_source(sexpr) -> source`. Uses the optional `kEmitSource` seam, which is
/// backed by `ccamr::sexpr::emit_source`; absent means `unsupported`.
inline ResultList to_source(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.to_source";
    const auto& text = detail::string_arg(args, 0, where, name);
    detail::check_size(text.size(), state.limits().source_bytes, where, name);
    const NativeFn* emitter = state.find_function(kEmitSource);
    if (emitter == nullptr)
        native_seams::unsupported(
            where, name,
            "no S-expression source emitter is installed (register the "
            "'__ccamr.sexpr.emit_source' seam)");
    const std::array<Value, 1> call{{Value(text)}};
    const Value source =
        (*emitter)(state, std::span<const Value>(call.data(), call.size()), where);
    if (!source.is_string())
        raise(ErrorKind::runtime, where, "ppx.to_source: emitter must return a string");
    detail::check_size(source.as_string()->size(), state.limits().source_bytes, where, name);
    return {source};
}

/// `from_source(source [, semantic [, spans]]) -> sexpr`.
inline ResultList from_source(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.from_source";
    const auto& source = detail::string_arg(args, 0, where, name);
    detail::check_size(source.size(), state.limits().source_bytes, where, name);
    sexpr::Options options;
    options.semantic = args.size() > 1 && args[1].truthy();
    options.spans = args.size() > 2 && args[2].truthy();
    Chunk chunk;
    try {
        chunk = ccamr::parse(source, state.limits());
    } catch (const Error& error) {
        const auto kind = error.category() == ErrorCategory::limit ? ErrorKind::limit
                                                                   : ErrorKind::compile;
        raise(kind, where, "ppx.from_source: " + std::string(error.what()));
    }
    std::string text = sexpr::serialize(chunk, options);
    detail::check_size(text.size(), state.limits().source_bytes, where, name);
    return {Value(std::move(text))};
}

/// Read one AST through EOF from the state's borrowed chunk input.
inline ResultList read(State& state, std::span<const Value>, Span where) {
    constexpr std::string_view name = "ppx.read";
    require_io(state, where, name);
    std::FILE* input = state.capabilities().chunk_stdin;
    if (input == nullptr)
        native_seams::unsupported(where, name, "no host input stream is installed");

    const std::size_t limit = detail::transfer_limit(state);
    std::string text;
    char buffer[4096];
    for (;;) {
        const std::size_t remaining = limit - text.size();
        const std::size_t request = remaining < sizeof buffer ? remaining + 1 : sizeof buffer;
        const std::size_t count = std::fread(buffer, 1, request, input);
        if (count > remaining)
            raise(ErrorKind::limit, where, "ppx.read: byte limit exceeded");
        text.append(buffer, count);
        if (count == request) continue;
        if (std::ferror(input)) raise(ErrorKind::runtime, where, "ppx.read: input stream failed");
        break;
    }
    const detail::Check check = detail::inspect(state, text, where);
    if (!check.ok)
        raise(ErrorKind::invalid_argument, where, "ppx.read: invalid AST: " + check.error);
    return {Value(std::move(text))};
}

/// Write one validated AST to stdout, without adding framing bytes.
inline ResultList write(State& state, std::span<const Value> args, Span where) {
    constexpr std::string_view name = "ppx.write";
    require_io(state, where, name);
    const auto& text = detail::string_arg(args, 0, where, name);
    detail::check_size(text.size(), detail::transfer_limit(state), where, name);
    const detail::Check check = detail::inspect(state, text, where);
    if (!check.ok)
        raise(ErrorKind::invalid_argument, where, "ppx.write: invalid AST: " + check.error);
    if (std::fwrite(text.data(), 1, text.size(), stdout) != text.size() || std::fflush(stdout) != 0)
        raise(ErrorKind::runtime, where, "ppx.write: output stream failed");
    return {Value(true)};
}

namespace detail {

using ResultFn = ResultList (*)(State&, std::span<const Value>, Span);

inline constexpr ResultFn kDispatch[] = {
    rewrite,  validate,  parse,      emit,     walk,      transform, find,
    make_node, tag,      children,   to_source, from_source, read,    write,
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
Value single_adapter(State& state, std::span<const Value> args, Span where) {
    return first_result<kDispatch[Index]>(state, args, where);
}

template <std::size_t Index>
ValueList multi_adapter(State& state, std::span<const Value> args, Span where) {
    return all_results<kDispatch[Index]>(state, args, where);
}

template <std::size_t... Index>
constexpr std::array<NativeFn, sizeof...(Index)> make_single(std::index_sequence<Index...>) {
    return {{&single_adapter<Index>...}};
}

template <std::size_t... Index>
constexpr std::array<NativeMultiFn, sizeof...(Index)> make_multi(std::index_sequence<Index...>) {
    return {{&multi_adapter<Index>...}};
}

inline constexpr std::size_t function_count = sizeof(kDispatch) / sizeof(kDispatch[0]);
inline constexpr auto kSingle = make_single(std::make_index_sequence<function_count>{});
inline constexpr auto kMulti = make_multi(std::make_index_sequence<function_count>{});

}  // namespace detail

/// Every implemented function name, in Lua's own naming.
inline constexpr std::string_view kNames[] = {
    "ppx.rewrite", "ppx.validate", "ppx.parse",       "ppx.emit",       "ppx.walk",
    "ppx.transform", "ppx.find",   "ppx.node",        "ppx.tag",        "ppx.children",
    "ppx.to_source", "ppx.from_source", "ppx.read",   "ppx.write",
};

static_assert(sizeof(kNames) / sizeof(kNames[0]) == detail::function_count,
              "kNames must list exactly the dispatched ppx functions");

/// Full result list for one `ppx.*` call. Returns false when `name` is not a
/// `ppx` function.
inline bool dispatch(std::string_view name, State& state, std::span<const Value> args,
                     Span where, ResultList& out) {
    for (std::size_t index = 0; index < detail::function_count; ++index) {
        if (name != kNames[index]) continue;
        out = detail::kDispatch[index](state, args, where);
        return true;
    }
    return false;
}

/// Registers the `ppx` library in `state`. Returns the number of names added.
inline std::size_t register_library(State& state) {
    std::size_t added = 0;
    for (std::size_t index = 0; index < detail::function_count; ++index) {
        if (state.register_function(kNames[index], detail::kSingle[index])) ++added;
        state.register_multi_function(kNames[index], detail::kMulti[index]);
    }
    return added;
}

}  // namespace ccamr::stdlib::ppx
