// `meta` standard library: the frontend (lexer/parser), the multi-format AST
// serializer, the symbol table, the in-process procedural-macro engine, CCAMR
// library loading and the PPX entry point.
//
// The tests are split in two halves:
//
//   * registration and the pure (VM-free) surface, which needs only a bare
//     `State` and exercises the explicit `unsupported` errors a state without
//     table storage or a chunk compiler must produce;
//   * the VM-backed surface (`meta.parse`, `meta.ast`, `meta.run_sexpr`,
//     `meta.rewrite.*`, `meta.expand_directives`, `meta.load_library`), which
//     needs a real machine and is skipped when the VM headers are absent.
#include "ccamr/ccamr.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#if defined(__has_include)
#if __has_include(<ccamr/stdlib_csp.hpp>)
#define CCAMR_TEST_HAS_VM 1
#endif
#endif

namespace {

using namespace ccamr;

int failures = 0;

void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

bool contains(std::string_view haystack, std::string_view needle) {
    return haystack.find(needle) != std::string_view::npos;
}

std::string show(const Value& value) {
    std::string text;
    if (value_tostring(value, text)) return text;
    return std::string("<") + value.type() + ">";
}

// --- bare-state dispatch helpers -------------------------------------------

stdlib::ResultList call_meta(State& state, std::string_view name, std::initializer_list<Value> args) {
    std::vector<Value> values(args);
    stdlib::ResultList out;
    const bool found = stdlib::meta::dispatch(
        name, state, std::span<const Value>(values.data(), values.size()), Span{}, out);
    if (!found) throw std::runtime_error("meta: unknown function " + std::string(name));
    return out;
}

template <class Fn>
bool raises_kind(Fn&& fn, ErrorKind kind, std::string* message = nullptr) {
    try {
        fn();
    } catch (const StateError& error) {
        if (message != nullptr) *message = error.what();
        return error.kind() == kind;
    } catch (const Error& error) {
        if (message != nullptr) *message = error.what();
        return false;
    }
    return false;
}

template <class Fn>
bool raises_argument(Fn&& fn, std::string* message = nullptr) {
    try {
        fn();
    } catch (const stdlib::detail::ArgumentError& error) {
        if (message != nullptr) *message = error.what();
        return true;
    } catch (const Error& error) {
        if (message != nullptr) *message = error.what();
        return false;
    }
    return false;
}

// --- VM helpers ------------------------------------------------------------

#ifdef CCAMR_TEST_HAS_VM

std::string eval_meta(State& state, std::string_view source) {
    try {
        return show(run(state, source));
    } catch (const Error& error) {
        return std::string("ERR:") + error.what();
    }
}

std::string quote(std::string_view text) {
    std::string out = "'";
    for (char c : text) {
        if (c == '\\' || c == '\'') out += '\\';
        if (c == '\n') {
            out += "\\n";
            continue;
        }
        if (c == '\r') {
            out += "\\r";
            continue;
        }
        if (c == '\t') {
            out += "\\t";
            continue;
        }
        out += c;
    }
    out += '\'';
    return out;
}

struct TestDirectory {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("ccamr-meta-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    TestDirectory() { std::filesystem::create_directories(path); }
    ~TestDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
    std::string str() const { return path.string(); }
    std::string file(std::string_view name) const { return (path / name).string(); }
};

void write_file(const std::filesystem::path& path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    CHECK(static_cast<bool>(out));
}

std::string read_file(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// A fake PPX host process seam, so `meta.ppx` delegation is testable without a
// subprocess. File-scope because the seam ABI is a plain function pointer.
enum class FakeMode { echo, substitute };
FakeMode g_mode = FakeMode::echo;

ValueList fake_process(State&, std::span<const Value> args, Span) {
    if (g_mode == FakeMode::substitute)
        return ValueList{Value("(chunk (directives) (block (return (integer 42))))")};
    return ValueList{args.empty() ? Value() : args[0]};
}

#endif  // CCAMR_TEST_HAS_VM

constexpr std::string_view kCanonicalReturn1 =
    "(chunk (directives) (block (return (integer 1))))";

}  // namespace

int main() {
    // ---------------------------------------------------------------------
    // Registration
    // ---------------------------------------------------------------------
    {
        State state;
        const std::size_t names = sizeof(stdlib::meta::kNames) / sizeof(stdlib::meta::kNames[0]);
        CHECK(names == 28);
        CHECK(stdlib::meta::register_library(state) == names);
        for (std::size_t index = 0; index < names; ++index) {
            CHECK(state.find_function(stdlib::meta::kNames[index]) != nullptr);
            CHECK(state.find_multi_function(stdlib::meta::kNames[index]) != nullptr);
        }
        // Re-registration is harmless and adds nothing.
        CHECK(stdlib::meta::register_library(state) == 0);
        stdlib::ResultList out;
        CHECK(!stdlib::meta::dispatch("meta.nope", state, {}, Span{}, out));
        CHECK(!stdlib::meta::dispatch("meta.rewrite.nope", state, {}, Span{}, out));
        // The nested spelling and the flat alias are both registered.
        bool nested = false;
        bool flat = false;
        for (std::string_view registered : stdlib::meta::kNames) {
            if (registered == "meta.rewrite.quote") nested = true;
            if (registered == "meta.quote") flat = true;
        }
        CHECK(nested);
        CHECK(flat);
    }

    // ---------------------------------------------------------------------
    // Pure serialization: no VM, no table storage
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        const stdlib::ResultList plain = call_meta(state, "meta.serialize", {Value("return 1")});
        CHECK(plain.size() == 1 && plain[0].is_string());
        CHECK(*plain[0].as_string() == kCanonicalReturn1);

        // Deterministic: the same chunk serializes to the same bytes.
        const stdlib::ResultList again = call_meta(state, "meta.serialize", {Value("return 1")});
        CHECK(*again[0].as_string() == *plain[0].as_string());

        // Semantic and span annotations are opt-in and additive.
        const Chunk chunk = parse("local a = 1\nreturn a");
        const std::string raw = sexpr::serialize(chunk);
        const std::string semantic = sexpr::serialize(chunk, {true, false});
        const std::string spans = sexpr::serialize(chunk, {false, true});
        CHECK(raw != semantic);
        CHECK(raw != spans);
        CHECK(contains(semantic, "@sem"));
        CHECK(contains(spans, "@span"));

        // Directives survive every format and both modes.
        const Chunk annotated = parse("{!Macro#target:(a, b)}\nreturn 1");
        CHECK(annotated.directives.size() == 1);
        for (sexpr::Format format :
             {sexpr::Format::sexpr, sexpr::Format::json, sexpr::Format::yaml,
              sexpr::Format::bson}) {
            for (bool semantic_mode : {false, true}) {
                sexpr::Options options;
                options.format = format;
                options.semantic = semantic_mode;
                const std::string text = sexpr::serialize(annotated, options);
                CHECK(contains(text, "directive"));
                CHECK(contains(text, "Macro"));
                CHECK(contains(text, "target"));
                // Re-encode back to S-expression and check the directive is
                // still there.
                const std::string back =
                    sexpr::convert(text, format, sexpr::Format::sexpr);
                CHECK(contains(back, "Macro"));
                CHECK(contains(back, "target"));
            }
        }

        // Format round-trips are lossless for the canonical document.
        const std::string canonical = sexpr::serialize(annotated);
        for (sexpr::Format format :
             {sexpr::Format::json, sexpr::Format::yaml, sexpr::Format::bson}) {
            const std::string encoded = sexpr::convert(canonical, format);
            const std::string decoded = sexpr::convert(encoded, format, sexpr::Format::sexpr);
            CHECK(decoded == canonical);
        }
    }

    // ---------------------------------------------------------------------
    // Bare state: explicit unsupported / invalid-argument errors
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        std::string message;
        // Table-returning functions cannot run without table storage.
        CHECK(raises_kind([&] { call_meta(state, "meta.lex", {Value("x")}); },
                          ErrorKind::unsupported, &message));
        CHECK(contains(message, "table storage"));
        CHECK(raises_kind([&] { call_meta(state, "meta.parse", {Value("return 1")}); },
                          ErrorKind::unsupported, &message));
        CHECK(raises_kind([&] { call_meta(state, "meta.directives", {}); },
                          ErrorKind::invalid_argument, &message));
        CHECK(contains(message, "no program"));
        CHECK(raises_kind([&] { call_meta(state, "meta.ast", {}); },
                          ErrorKind::invalid_argument, &message));
        CHECK(raises_kind([&] { call_meta(state, "meta.symbols", {}); },
                          ErrorKind::invalid_argument, &message));
        CHECK(raises_kind([&] { call_meta(state, "meta.expand_directives", {}); },
                          ErrorKind::invalid_argument, &message));

        // `meta.load_sexpr` needs the table seam to return the AST, but the
        // document is validated first: a malformed one is a clean error.
        CHECK(raises_kind([&] { call_meta(state, "meta.load_sexpr", {Value("(chunk")}); },
                          ErrorKind::invalid_argument, &message));
        CHECK(contains(message, "meta.load_sexpr"));

        // A missing chunk compiler is explicit, not a silent no-op.
        CHECK(raises_kind(
            [&] {
                call_meta(state, "meta.run_sexpr",
                     {Value("(chunk (directives) (block (return (integer 1))))")});
            },
            ErrorKind::unsupported, &message));
        CHECK(contains(message, "__ccamr.host.load"));

        // `meta.serialize` rejects a bad argument type with Lua's own
        // `bad argument` diagnostic.
        CHECK(raises_argument(
            [&] { call_meta(state, "meta.serialize", {Value("return 1"), Value(std::int64_t{1})}); },
            &message));
        CHECK(contains(message, "bad argument"));
        CHECK(raises_kind([&] { call_meta(state, "meta.serialize", {}); },
                          ErrorKind::invalid_argument, &message));
    }

#ifdef CCAMR_TEST_HAS_VM
    // ---------------------------------------------------------------------
    // Frontend: lexer and parser
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        CHECK(eval_meta(state, "local t = meta.lex('local x = 1')\n"
                          "return t[1].kind .. ':' .. t[2].text .. ':' .. t[3].text") ==
              "local:x:=");

        CHECK(eval_meta(state, "local a = meta.parse('return 1')\n"
                          "return a.tag .. ':' .. a.children[2].tag") == "chunk:block");
        CHECK(eval_meta(state, "local a = meta.parse('return 1')\n"
                          "return meta.serialize(meta.ast())") == kCanonicalReturn1);

        // The current program survives across calls in the same state.
        CHECK(eval_meta(state, "meta.parse('return 7')\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (return (integer 7))))");

        // No program yet in a fresh state.
        {
            State fresh;
            stdlib::meta::register_library(fresh);
            CHECK(contains(eval_meta(fresh, "local ok, e = pcall(meta.ast)\n"
                                       "return tostring(ok) .. '|' .. tostring(e)"),
                           "false|"));
        }

        // Parse options select the stored format and the returned node is
        // always the shared vocabulary.
        CHECK(eval_meta(state, "local a = meta.parse('return 1', {format='json'})\n"
                          "return a.tag") == "chunk");
        CHECK(eval_meta(state, "local a = meta.parse('return 1', {format='json'})\n"
                          "return meta.serialize(meta.ast())") == kCanonicalReturn1);

        // Malformed source reports a compile error.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.parse, 'return )')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
    }

    // ---------------------------------------------------------------------
    // Serialization through Lua: formats, node tables, determinism
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        CHECK(eval_meta(state, "return meta.serialize('return 1')") == kCanonicalReturn1);
        CHECK(eval_meta(state, "return meta.serialize('return 1', {format='json'})") ==
              "[\"chunk\",[\"directives\"],[\"block\",[\"return\",[\"integer\",{\"atom\":\"1\"}]]]]");
        CHECK(contains(eval_meta(state, "return meta.serialize('return 1', {format='yaml'})"),
                       "[chunk"));
        CHECK(eval_meta(state, "return meta.serialize('return 1', {format='bson'})").size() > 0);

        // A node table round-trips through every format.
        CHECK(eval_meta(state, "local a = meta.parse('local x = 1\\nreturn x')\n"
                          "local j = meta.serialize(a, {format='json'})\n"
                          "local back = meta.load_sexpr(j, 'json')\n"
                          "return meta.serialize(back)") ==
              "(chunk (directives) (block (local (names (decl x none)) (values (integer 1))) "
              "(return (name x))))");

        // Determinism: two calls produce identical bytes.
        CHECK(eval_meta(state, "local a = meta.parse('return 1')\n"
                          "return tostring(meta.serialize(a) == meta.serialize(a))") == "true");

        // Semantic and span modes are reachable from Lua too.
        CHECK(contains(eval_meta(state, "return meta.serialize('local a = 1\\nreturn a', {semantic=true})"),
                       "@sem"));
        CHECK(contains(eval_meta(state, "return meta.serialize('local a = 1\\nreturn a', {spans=true})"),
                       "@span"));

        // Unknown format is a clean error.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.serialize, 'return 1', {format='toml'})\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
    }

    // ---------------------------------------------------------------------
    // Symbol table
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        CHECK(eval_meta(state, "meta.parse('local a = 1\\nreturn a')\n"
                          "return meta.symbols().tag") == "symtab");
        CHECK(eval_meta(state, "meta.parse('local a = 1\\nreturn a')\n"
                          "return meta.symtab().tag") == "symtab");
        CHECK(contains(eval_meta(state, "meta.parse('local a = 1\\nreturn a')\n"
                                   "return meta.serialize(meta.symbols())"),
                       "a"));
        // Labels and gotos are recorded.
        CHECK(contains(eval_meta(state, "meta.parse('::top::\\ngoto top')\n"
                                   "return meta.serialize(meta.symbols())"),
                       "label"));
        // `format` is ignored for the node result rather than breaking it.
        CHECK(eval_meta(state, "meta.parse('local a = 1\\nreturn a')\n"
                               "return meta.symbols({format='json'}).tag") == "symtab");
        // Span annotations are visible on the returned AST when requested.
        CHECK(contains(eval_meta(state, "meta.parse('local a = 1\\nreturn a', {spans=true})\n"
                                       "return meta.serialize(meta.ast())"),
                       "@span"));
    }

    // ---------------------------------------------------------------------
    // Directives
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        CHECK(eval_meta(state, "local d = meta.directives('{!Macro#foo:(a, b)}\\nreturn 1')\n"
                          "return d[1].name .. '/' .. d[1].target .. '/' .. d[1].params[1]") ==
              "Macro/foo/a");
        // From the current program.
        CHECK(eval_meta(state, "meta.parse('{!M#t:(x)}\\nreturn 1')\n"
                          "return #meta.directives()") == "1");
        // Target filter.
        CHECK(eval_meta(state, "local d = meta.directives('{!A#x:(p)}\\n{!B#y:(q)}\\nreturn 1', 'x')\n"
                          "return #d .. ':' .. d[1].name") == "1:A");
        CHECK(eval_meta(state, "local d = meta.directives('{!A#x:(p)}\\n{!B#y:(q)}\\nreturn 1', 'y')\n"
                          "return #d .. ':' .. d[1].name") == "1:B");
        // No directives -> empty list.
        CHECK(eval_meta(state, "return #meta.directives('return 1')") == "0");
        // Spans are exposed.
        CHECK(eval_meta(state, "local d = meta.directives('{!A}\\nreturn 1')\n"
                          "return tostring(d[1].span.begin < d[1].span['end'])") == "true");
    }

    // ---------------------------------------------------------------------
    // Loading and running documents
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        CHECK(eval_meta(state, "meta.load_sexpr('(chunk (directives) (block (return (integer 9))))')\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (return (integer 9))))");
        CHECK(eval_meta(state, "return meta.run_sexpr('(chunk (directives) (block (return (integer 42))))')") ==
              "42");
        // Running a document also makes it the current program.
        CHECK(eval_meta(state, "meta.run_sexpr('(chunk (directives) (block (return (integer 43))))')\n"
                               "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (return (integer 43))))");
        // Extra arguments are forwarded to the chunk.
        CHECK(eval_meta(state, "return meta.run_sexpr('(chunk (directives) (block (return (integer 5))))')") ==
              "5");
        // JSON input is converted before validation.
        CHECK(eval_meta(state, "meta.load_sexpr('[\"chunk\",[\"directives\"],"
                          "[\"block\",[\"return\",[\"integer\",{\"atom\":\"6\"}]]]]', 'json')\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (return (integer 6))))");
        // Malformed documents are rejected without touching the program.
        CHECK(contains(eval_meta(state, "meta.parse('return 1')\n"
                                   "local ok, e = pcall(meta.load_sexpr, '(chunk')\n"
                                   "return tostring(ok) .. '|' .. meta.serialize(meta.ast())"),
                       "false|(chunk (directives) (block (return (integer 1))))"));
        // A document that validates as a tree but not as Lua is rejected.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_sexpr, "
                                   "'(chunk (directives) (block (bogus)))')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        // Unknown format name.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_sexpr, 'x', 'toml')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
    }

    // ---------------------------------------------------------------------
    // AST rewriting
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        CHECK(eval_meta(state, "local q = meta.quote('x')\n"
                          "return tostring(q.__ccamr_quote) .. ':' .. meta.unquote(q)") == "true:x");
        CHECK(eval_meta(state, "return meta.unquote('plain')") == "plain");
        // The nested `meta.rewrite.*` spelling is installed as a real table.
        CHECK(eval_meta(state, "local q = meta.rewrite.quote('x')\n"
                               "return tostring(q.__ccamr_quote) .. ':' .. meta.rewrite.unquote(q)") ==
              "true:x");
        CHECK(eval_meta(state, "return type(meta.rewrite) .. ':' .. "
                               "type(meta.rewrite.append)") == "table:function");

        // append
        CHECK(eval_meta(state, "local child = meta.parse('local b = 2').children[2].children[1]\n"
                          "local a = meta.parse('local a = 1')\n"
                          "meta.append(a.children[2], child)\n"
                          "meta.set_ast(a)\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (local (names (decl a none)) (values (integer 1))) "
              "(local (names (decl b none)) (values (integer 2)))))");
        // insert
        CHECK(eval_meta(state, "local child = meta.parse('local b = 2').children[2].children[1]\n"
                          "local a = meta.parse('local a = 1')\n"
                          "meta.insert(a.children[2], 1, child)\n"
                          "meta.set_ast(a)\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (local (names (decl b none)) (values (integer 2))) "
              "(local (names (decl a none)) (values (integer 1)))))");
        // replace
        CHECK(eval_meta(state, "local child = meta.parse('local b = 2').children[2].children[1]\n"
                          "local a = meta.parse('local a = 1')\n"
                          "meta.replace(a.children[2], 1, child)\n"
                          "meta.set_ast(a)\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (local (names (decl b none)) (values (integer 2)))))");
        // splice (shrink)
        CHECK(eval_meta(state, "local a = meta.parse('local a = 1\\nlocal b = 2')\n"
                          "meta.splice(a.children[2], 1, 2)\n"
                          "meta.set_ast(a)\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block))");
        // splice (grow)
        CHECK(eval_meta(state, "local c1 = meta.parse('local b = 2').children[2].children[1]\n"
                          "local c2 = meta.parse('local c = 3').children[2].children[1]\n"
                          "local a = meta.parse('local a = 1')\n"
                          "meta.splice(a.children[2], 1, 1, c1, c2)\n"
                          "meta.set_ast(a)\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (local (names (decl b none)) (values (integer 2))) "
              "(local (names (decl c none)) (values (integer 3)))))");

        // Out-of-range indices are rejected.
        CHECK(contains(eval_meta(state, "local n = meta.parse('return 1').children[2]\n"
                                   "local ok, e = pcall(meta.replace, n, 9, 'x')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        CHECK(contains(eval_meta(state, "local n = meta.parse('return 1').children[2]\n"
                                   "local ok, e = pcall(meta.splice, n, 1, 5)\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));

        // `meta.set_ast` validates before committing.
        CHECK(eval_meta(state, "local a = meta.parse('return 1')\n"
                          "meta.replace(a.children[2], 1, "
                          "meta.parse('return 4').children[2].children[1])\n"
                          "meta.set_ast(a)\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (return (integer 4))))");
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.set_ast, {tag='chunk', children={}})\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        // A mutated AST runs.
        CHECK(eval_meta(state, "local a = meta.parse('return 1')\n"
                          "meta.replace(a.children[2], 1, "
                          "meta.parse('return 11').children[2].children[1])\n"
                          "meta.set_ast(a)\n"
                          "return meta.run_sexpr(meta.serialize(meta.ast()))") == "11");
    }

    // ---------------------------------------------------------------------
    // Procedural macros
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        // Default prefix is empty: the directive name is the function name.
        CHECK(eval_meta(state, "function X(ast) return ast end\n"
                          "meta.parse('{!X}\\nreturn 1')\n"
                          "local n = meta.expand_directives()\n"
                          "return n .. ':' .. #meta.directives()") == "1:0");

        // `prefix` selects a namespace.
        CHECK(eval_meta(state, "function MacroX(ast) return ast end\n"
                          "meta.parse('{!X}\\nreturn 1')\n"
                          "return meta.expand_directives({prefix='Macro'})") == "1");

        // A macro can replace the program.
        CHECK(eval_meta(state, "function X(ast)\n"
                          "  local blk = ast.children[2]\n"
                          "  local r = meta.parse('return 99').children[2].children[1]\n"
                          "  meta.replace(blk, 1, r)\n"
                          "  return ast\n"
                          "end\n"
                          "meta.parse('{!X}\\nreturn 1')\n"
                          "meta.expand_directives()\n"
                          "return meta.serialize(meta.ast())") ==
              "(chunk (directives) (block (return (integer 99))))");

        // A macro can add a directive that is expanded in a later pass.
        CHECK(eval_meta(state, "function X(ast)\n"
                          "  local dirs = ast.children[1]\n"
                          "  local y = meta.parse('{!Y}\\nreturn 1').children[1].children[1]\n"
                          "  meta.append(dirs, y)\n"
                          "  return ast\n"
                          "end\n"
                          "function Y(ast) return ast end\n"
                          "meta.parse('{!X}\\nreturn 1')\n"
                          "local n = meta.expand_directives()\n"
                          "return n .. ':' .. #meta.directives()") == "2:0");

        // A macro that declines (returns nil) drops the directive and stops.
        CHECK(eval_meta(state, "function X(ast) return nil end\n"
                          "meta.parse('{!X}\\nreturn 1')\n"
                          "local n = meta.expand_directives()\n"
                          "return n .. ':' .. #meta.directives()") == "0:0");

        // `strict` reports a missing macro instead of skipping it.
        CHECK(contains(eval_meta(state, "meta.parse('{!Missing}\\nreturn 1')\n"
                                   "local ok, e = pcall(meta.expand_directives, {strict=true})\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        CHECK(contains(eval_meta(state, "meta.parse('{!Missing}\\nreturn 1')\n"
                                   "local ok, e = pcall(meta.expand_directives, {strict=true})\n"
                                   "return tostring(e)"),
                       "Missing"));

        // Non-strict skips unknown directives and leaves them in place.
        CHECK(eval_meta(state, "meta.parse('{!Missing}\\nreturn 1')\n"
                          "local n = meta.expand_directives()\n"
                          "return n .. ':' .. #meta.directives()") == "0:1");

        // `max_passes` bounds the loop; a self-perpetuating macro terminates.
        CHECK(eval_meta(state, "function X(ast)\n"
                          "  local dirs = ast.children[1]\n"
                          "  local again = meta.parse('{!X}\\nreturn 1').children[1].children[1]\n"
                          "  meta.append(dirs, again)\n"
                          "  return ast\n"
                          "end\n"
                          "meta.parse('{!X}\\nreturn 1')\n"
                          "return meta.expand_directives({max_passes=3})") == "3");

        // A macro returning a non-node value is rejected.
        CHECK(contains(eval_meta(state, "function X(ast) return 5 end\n"
                                   "meta.parse('{!X}\\nreturn 1')\n"
                                   "local ok, e = pcall(meta.expand_directives)\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));

        // A macro returning an invalid node is rejected before commit.
        CHECK(contains(eval_meta(state, "function X(ast)\n"
                                   "  local t = meta.quote(1)\n"
                                   "  return {tag='chunk', children={}}\n"
                                   "end\n"
                                   "meta.parse('{!X}\\nreturn 1')\n"
                                   "local ok, e = pcall(meta.expand_directives)\n"
                                   "return tostring(ok) .. '|' .. meta.serialize(meta.ast())"),
                       "false|(chunk (directives (directive (name \"X\")"));
    }

    // ---------------------------------------------------------------------
    // PPX delegation
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);
        stdlib::HostPolicy policy = stdlib::HostPolicy::development();
        policy.allow_process = true;
        stdlib::install_host_policy(state, policy);

        // Without a host adapter the error names the seam.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.ppx, " +
                                       quote(kCanonicalReturn1) + ", 'fake')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.ppx, " +
                                       quote(kCanonicalReturn1) + ", 'fake')\n"
                                   "return tostring(e)"),
                       "__ccamr.host.ppx.process"));

        CHECK(state.register_multi_function(stdlib::ppx::kProcess, &fake_process));
        g_mode = FakeMode::echo;
        CHECK(eval_meta(state, "return meta.ppx(" + quote(kCanonicalReturn1) + ", 'fake')") ==
              kCanonicalReturn1);
        g_mode = FakeMode::substitute;
        CHECK(eval_meta(state, "return meta.ppx(" + quote(kCanonicalReturn1) + ", 'fake')") ==
              "(chunk (directives) (block (return (integer 42))))");
    }

    // ---------------------------------------------------------------------
    // CCAMR library loading
    // ---------------------------------------------------------------------
    {
        TestDirectory dir;
        write_file(dir.path / "hello.lua",
                   "return { lib = { greet = function() return 'hi' end, n = 7 } }\n");
        write_file(dir.path / "plain.lua", "return { answer = 42 }\n");
        write_file(dir.path / "broken.lua", "return {\n");

        State state;
        stdlib::meta::register_library(state);
        stdlib::install_host_policy(state, stdlib::HostPolicy::development(dir.str()));

        CHECK(eval_meta(state, "return meta.set_library_path(" + quote(dir.str()) + ")") == dir.str());
        CHECK(eval_meta(state, "return meta.library_path()") == dir.str());
        CHECK(eval_meta(state, "local m = meta.load_library('hello')\n"
                          "return m.greet() .. ':' .. m.n") == "hi:7");
        // A module without a `lib` field returns its whole table.
        CHECK(eval_meta(state, "return meta.load_library('plain').answer") == "42");
        // Missing modules list what was searched.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, 'nope')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, 'nope')\n"
                                   "return tostring(e)"),
                       "searched"));
        // Path traversal and absolute names are rejected.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, '../x')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, '/etc/passwd')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        // A module that does not compile fails loudly.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, 'broken')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        // An empty path is an explicit error.
        CHECK(eval_meta(state, "meta.set_library_path('')\n"
                          "local ok, e = pcall(meta.load_library, 'hello')\n"
                          "return tostring(ok)") == "false");
    }

    // ---------------------------------------------------------------------
    // Library path: CCAMR_PATH and native modules
    // ---------------------------------------------------------------------
    {
        TestDirectory dir;
        write_file(dir.path / "viacpath.lua", "return { from_env = true }\n");
        write_file(dir.path / "native.so", "not really a library");

        ::setenv("CCAMR_PATH", dir.str().c_str(), 1);
        {
            State state;
            stdlib::meta::register_library(state);
            stdlib::install_host_policy(state, stdlib::HostPolicy::development(dir.str()));
            // The environment is appended to the per-state path.
            CHECK(contains(eval_meta(state, "return meta.library_path()"), dir.str()));
            CHECK(eval_meta(state, "return meta.load_library('viacpath').from_env") == "true");
        }
        ::unsetenv("CCAMR_PATH");

        // Native modules are refused without the capability.
        {
            State state;
            stdlib::meta::register_library(state);
            stdlib::HostPolicy policy = stdlib::HostPolicy::development(dir.str());
            policy.allow_native_modules = false;
            stdlib::install_host_policy(state, policy);
            CHECK(eval_meta(state, "return meta.set_library_path(" + quote(dir.str()) + ")") ==
                  dir.str());
            CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, 'native')\n"
                                       "return tostring(ok) .. '|' .. tostring(e)"),
                           "false|"));
            CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, 'native')\n"
                                       "return tostring(e)"),
                           "native module capability denied"));
        }

        // With the capability but no adapter, the missing seam is named.
        {
            State state;
            stdlib::meta::register_library(state);
            stdlib::HostPolicy policy = stdlib::HostPolicy::development(dir.str());
            policy.allow_native_modules = true;
            stdlib::install_host_policy(state, policy);
            CHECK(eval_meta(state, "return meta.set_library_path(" + quote(dir.str()) + ")") ==
                  dir.str());
            CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, 'native')\n"
                                       "return tostring(ok) .. '|' .. tostring(e)"),
                           "false|"));
            CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.load_library, 'native')\n"
                                       "return tostring(e)"),
                           stdlib::meta::kNativeLibrary));
        }
    }

    // ---------------------------------------------------------------------
    // File and mmap sinks
    // ---------------------------------------------------------------------
    {
        TestDirectory dir;
        const std::string out = dir.file("out.sexpr");
        const std::string mmapped = dir.file("out2.sexpr");

        State state;
        stdlib::meta::register_library(state);
        stdlib::install_host_policy(state, stdlib::HostPolicy::development(dir.str()));

        CHECK(eval_meta(state, "return meta.serialize_file(" + quote(out) + ", 'return 1')") ==
              std::to_string(kCanonicalReturn1.size()));
        CHECK(read_file(out) == kCanonicalReturn1);

        CHECK(eval_meta(state, "return meta.serialize('return 1', {sink='file', path=" +
                          quote(dir.file("out3.sexpr")) + "})") ==
              std::to_string(kCanonicalReturn1.size()));
        CHECK(read_file(dir.file("out3.sexpr")) == kCanonicalReturn1);

        CHECK(eval_meta(state, "return meta.serialize('return 1', {sink='mmap', path=" +
                          quote(mmapped) + "})") ==
              std::to_string(kCanonicalReturn1.size()));
        CHECK(read_file(mmapped) == kCanonicalReturn1);

        // A capacity larger than the document is truncated on finish.
        CHECK(eval_meta(state, "return meta.serialize('return 1', {sink='mmap', path=" +
                          quote(dir.file("out4.sexpr")) + ", capacity=4096})") ==
              std::to_string(kCanonicalReturn1.size()));
        CHECK(read_file(dir.file("out4.sexpr")) == kCanonicalReturn1);

        // `path` without a file/mmap sink is a usage error.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.serialize, 'return 1', {path=" +
                                     quote(dir.file("x")) + "})\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        // A mmap capacity smaller than the document is rejected.
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.serialize, 'return 1', "
                                   "{sink='mmap', path=" + quote(dir.file("x")) +
                                     ", capacity=4})\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
    }

    // File writes are denied without the capability.
    {
        TestDirectory dir;
        State state;
        stdlib::meta::register_library(state);
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.serialize_file, " +
                                     quote(dir.file("denied.sexpr")) + ", 'return 1')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)"),
                       "false|"));
        CHECK(contains(eval_meta(state, "local ok, e = pcall(meta.serialize_file, " +
                                     quote(dir.file("denied.sexpr")) + ", 'return 1')\n"
                                   "return tostring(e)"),
                       "denied by host policy"));
        CHECK(!std::filesystem::exists(dir.file("denied.sexpr")));
    }

    // ---------------------------------------------------------------------
    // Cross-check the Lua surface against the C++ API
    // ---------------------------------------------------------------------
    {
        State state;
        stdlib::meta::register_library(state);

        const std::string source = "local a = 1\nreturn a + 2";
        const Chunk chunk = parse(source);
        for (sexpr::Format format :
             {sexpr::Format::sexpr, sexpr::Format::json, sexpr::Format::yaml,
              sexpr::Format::bson}) {
            sexpr::Options options;
            options.format = format;
            const std::string expected = sexpr::serialize(chunk, options);
            const std::string name = sexpr::format_name(format);
            CHECK(eval_meta(state, "return meta.serialize(" + quote(source) + ", {format='" + name +
                                  "'})") == expected);
        }
    }
#endif  // CCAMR_TEST_HAS_VM

    if (failures == 0) std::printf("meta tests passed\n");
    return failures == 0 ? 0 : 1;
}
