// `ppx` standard library: the host-seam rewrite path (with a registered fake
// seam, so no subprocess is needed) and the authoring helpers that let a
// CCAMR/Lua program act as a PPX transform. The optional real-subprocess
// adapter test runs only when `tools/ppx_process.hpp` is on the include path
// and the platform provides it; otherwise it is skipped.
#include "ccamr/vm.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#if defined(__has_include)
#if __has_include("ppx_process.hpp")
#include "ppx_process.hpp"
#define CCAMR_TEST_HAS_PPX_PROCESS 1
#endif
#endif

#if defined(CCAMR_TEST_HAS_PPX_PROCESS)
#include <unistd.h>
#endif

using namespace ccamr;

static int failures = 0;

static void check(bool ok, const char* what, int line) {
    if (ok) return;
    std::fprintf(stderr, "FAIL line %d: %s\n", line, what);
    ++failures;
}
#define CHECK(x) check((x), #x, __LINE__)

// --- fake host process seam ------------------------------------------------
//
// A test fixture, not library state: the seam ABI is a plain function pointer,
// so the mode and the captured argv have to live at file scope.
namespace {

enum class FakeMode { echo, substitute, two_results, not_a_string, invalid_output };

FakeMode g_mode = FakeMode::echo;
std::vector<std::string> g_argv;

ValueList fake_process(State&, std::span<const Value> args, Span) {
    g_argv.clear();
    for (const Value& value : args) {
        const std::string* text = value.as_string();
        g_argv.push_back(text == nullptr ? std::string("<non-string>") : *text);
    }
    switch (g_mode) {
    case FakeMode::echo: return ValueList{args[0]};
    case FakeMode::substitute:
        return ValueList{Value("(chunk (directives) (block (return (integer 42))))")};
    case FakeMode::two_results:
        return ValueList{args[0], args[0]};
    case FakeMode::not_a_string: return ValueList{Value(std::int64_t{1})};
    case FakeMode::invalid_output: return ValueList{Value("(chunk (block")};
    }
    return ValueList{args[0]};
}

Value fake_emitter(State&, std::span<const Value> args, Span) {
    if (args.empty() || !args[0].is_string()) return Value("return nil");
    return Value("return 'emitted'");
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

std::string show(Value value) {
    std::string text;
    if (value_tostring(value, text)) return text;
    return std::string("<") + value.type() + ">";
}

std::string eval(State& state, std::string_view source) {
    try {
        const Program program = compile(source, state.limits());
        return show(state_execute(state, program));
    } catch (const Error& error) {
        return std::string("ERR:") + error.what();
    }
}

bool contains(std::string_view haystack, std::string_view needle) {
    return haystack.find(needle) != std::string_view::npos;
}

stdlib::HostPolicy process_policy() {
    stdlib::HostPolicy policy;
    policy.allow_process = true;
    return policy;
}

constexpr std::string_view kChunk = "(chunk (directives) (block (return (integer 1))))";

}  // namespace

int main() {
    // --- registration -------------------------------------------------------
    {
        State state;
        const std::size_t added = stdlib::ppx::register_library(state);
        const std::size_t names = sizeof(stdlib::ppx::kNames) / sizeof(stdlib::ppx::kNames[0]);
        CHECK(names == 14);
        CHECK(added == names);
        for (std::size_t index = 0; index < names; ++index) {
            CHECK(state.find_function(stdlib::ppx::kNames[index]) != nullptr);
            CHECK(state.find_multi_function(stdlib::ppx::kNames[index]) != nullptr);
        }
        // The host seam is never registered by the library itself.
        CHECK(state.find_multi_function(stdlib::ppx::kProcess) == nullptr);
        stdlib::ResultList out;
        CHECK(!stdlib::ppx::dispatch("ppx.nope", state, {}, Span{}, out));
        const std::array<Value, 1> block{{Value("(block)")}};
        CHECK(stdlib::ppx::dispatch("ppx.validate", state,
                                    std::span<const Value>(block.data(), block.size()), Span{},
                                    out));
        CHECK(out.size() == 1 && out[0].truthy());
        // Re-registration is harmless and adds nothing.
        CHECK(stdlib::ppx::register_library(state) == 0);
    }

    // --- rewrite without an adapter ----------------------------------------
    {
        State state;
        stdlib::install_host_policy(state, process_policy());
        const std::string result =
            eval(state, "local ok, e = pcall(ppx.rewrite, " + quote(kChunk) +
                            ", 'fake-ppx')\n"
                            "return tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "false|"));
        CHECK(contains(result, "no host process adapter is installed"));
        CHECK(contains(result, stdlib::ppx::kProcess));
    }

    // --- rewrite denied by host policy -------------------------------------
    {
        State state;  // default policy: nothing allowed
        state.register_multi_function(stdlib::ppx::kProcess, &fake_process);
        g_mode = FakeMode::echo;
        const std::string result =
            eval(state, "local ok, e = pcall(ppx.rewrite, " + quote(kChunk) +
                            ", 'fake-ppx')\n"
                            "return tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "false|"));
        CHECK(contains(result, "process capability denied by host policy"));
    }

    // --- rewrite through the fake seam -------------------------------------
    {
        State state;
        stdlib::install_host_policy(state, process_policy());
        CHECK(state.register_multi_function(stdlib::ppx::kProcess, &fake_process));

        g_mode = FakeMode::echo;
        const std::string echoed =
            eval(state, "return ppx.rewrite(" + quote(kChunk) + ", 'fake-ppx', 'a', 'b')\n");
        CHECK(echoed == kChunk);
        CHECK(g_argv.size() == 4);
        CHECK(g_argv[0] == kChunk);
        CHECK(g_argv[1] == "fake-ppx");
        CHECK(g_argv[2] == "a");
        CHECK(g_argv[3] == "b");

        g_mode = FakeMode::substitute;
        const std::string rewritten =
            eval(state, "return ppx.rewrite(" + quote(kChunk) + ", 'fake-ppx')\n");
        CHECK(rewritten == "(chunk (directives) (block (return (integer 42))))");

        // The adapter's result list is checked, not trusted.
        g_mode = FakeMode::two_results;
        std::string result = eval(state, "local ok, e = pcall(ppx.rewrite, " + quote(kChunk) +
                                             ", 'fake-ppx')\nreturn tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "false|"));
        CHECK(contains(result, "must return one string"));

        g_mode = FakeMode::not_a_string;
        result = eval(state, "local ok, e = pcall(ppx.rewrite, " + quote(kChunk) +
                                 ", 'fake-ppx')\nreturn tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "must return one string"));

        // Invalid output is rejected after the adapter returns.
        g_mode = FakeMode::invalid_output;
        result = eval(state, "local ok, e = pcall(ppx.rewrite, " + quote(kChunk) +
                                 ", 'fake-ppx')\nreturn tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "false|"));
        CHECK(contains(result, "invalid output AST"));

        // Invalid input is rejected before the adapter runs.
        g_mode = FakeMode::echo;
        g_argv.clear();
        result = eval(state, "local ok, e = pcall(ppx.rewrite, '(chunk (block', 'fake-ppx')\n"
                             "return tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "invalid input AST"));
        CHECK(g_argv.empty());

        // A NUL byte and an empty executable are explicit argument errors.
        result = eval(state, "local ok, e = pcall(ppx.rewrite, '(chunk' .. string.char(0) ..\n"
                             "  '(block))', 'fake-ppx')\n"
                             "return tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "must not contain NUL"));
        result = eval(state, "local ok, e = pcall(ppx.rewrite, " + quote(kChunk) +
                                 ", '')\nreturn tostring(ok) .. '|' .. tostring(e)\n");
        CHECK(contains(result, "executable must be nonempty"));
    }

    // --- authoring helpers --------------------------------------------------
    {
        State state;
        stdlib::install_host_policy(state, process_policy());
        state.register_multi_function(stdlib::ppx::kProcess, &fake_process);
        g_mode = FakeMode::echo;

        CHECK(eval(state, "return tostring(ppx.validate(" + quote(kChunk) + "))") == "true");
        CHECK(eval(state, "return ppx.emit(ppx.parse(" + quote(kChunk) + "))") == kChunk);
        CHECK(eval(state, "return ppx.tag(ppx.parse(" + quote(kChunk) + "))") == "chunk");
        CHECK(eval(state, "return tostring(#ppx.children(ppx.parse(" + quote(kChunk) + ")))") ==
              "2");

        // Pre-order walk visits one node per '(' in the serialized form.
        std::size_t opens = 0;
        for (char c : kChunk) opens += c == '(' ? 1u : 0u;
        CHECK(eval(state, "local n = 0\n"
                          "ppx.walk(ppx.parse(" + quote(kChunk) + "), function() n = n + 1 end)\n"
                          "return tostring(n)\n") == std::to_string(opens));

        // find/tag/children navigate the shared node vocabulary.
        CHECK(eval(state, "local n = ppx.find(ppx.parse(" + quote(kChunk) + "), 'integer')\n"
                          "return ppx.tag(n) .. '|' .. n.children[1]\n") == "integer|1");
        CHECK(eval(state, "local n = ppx.find(ppx.parse(" + quote(kChunk) + "), 'missing')\n"
                          "return tostring(n)\n") == "nil");

        // transform is bottom-up and may replace any node.
        CHECK(eval(state, "local n = ppx.transform(ppx.parse(" + quote(kChunk) + "),\n"
                          "  function(node)\n"
                          "    if ppx.tag(node) == 'integer' then return ppx.node('integer', '42') end\n"
                          "  end)\n"
                          "return ppx.emit(n)\n") ==
              "(chunk (directives) (block (return (integer 42))))");

        // A callback returning a non-node is an explicit error.
        CHECK(contains(eval(state, "local ok, e = pcall(ppx.transform, ppx.parse(" + quote(kChunk) +
                                   "), function() return 1 end)\n"
                                   "return tostring(ok) .. '|' .. tostring(e)\n"),
                       "callback must return a node table or nil"));

        // node/tag/children construct a fresh tree.
        CHECK(eval(state, "local n = ppx.node('block', ppx.node('nil'))\n"
                          "return ppx.tag(n) .. '|' .. #ppx.children(n) .. '|' ..\n"
                          "       ppx.tag(ppx.children(n)[1])\n") == "block|1|nil");

        // Atoms may not smuggle whitespace, parentheses or quotes.
        CHECK(eval(state, "local ok = pcall(ppx.node, 'integer', '4 2')\nreturn tostring(ok)\n") ==
              "false");
        CHECK(eval(state, "local ok = pcall(function() return ppx.emit(ppx.node('integer', '4 2')) end)\n"
                          "return tostring(ok)\n") == "false");

        // Quoted string atoms round-trip through the '@string' node.
        const std::string with_string = sexpr::serialize("return \"a\\nb\"");
        CHECK(eval(state, "local n = ppx.find(ppx.parse(" + quote(with_string) + "), 'string')\n"
                          "return ppx.tag(n.children[1]) .. '|' .. n.children[1].children[1]\n") ==
              std::string("@string|a\nb"));
        CHECK(eval(state, "return ppx.emit(ppx.parse(" + quote(with_string) + "))") == with_string);
        CHECK(eval(state, "return ppx.emit(ppx.node('string', ppx.node('@string', 'a b')))") ==
              "(string \"a b\")");
        CHECK(eval(state, "local ok = pcall(ppx.node, '@string', 'x', 'y')\nreturn tostring(ok)\n") ==
              "false");

        // validate reports a diagnostic instead of raising.
        CHECK(eval(state, "local ok, e = ppx.validate('(integer 1)')\n"
                          "return tostring(ok) .. '|' .. tostring(e:find('root node'))\n") ==
              "false|1");
        CHECK(eval(state, "local ok = ppx.validate('(block')\nreturn tostring(ok)\n") == "false");
        CHECK(eval(state, "local ok = ppx.validate('(block)')\nreturn tostring(ok)\n") == "true");

        // Only the S-expression format is implemented here.
        CHECK(contains(eval(state, "local ok, e = pcall(ppx.parse, '(block)', 'json')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)\n"),
                       "only 'sexpr' is implemented"));

        // from_source uses the declared serializer and round-trips.
        CHECK(eval(state, "local s = ppx.from_source('return 1')\n"
                          "return ppx.emit(ppx.parse(s))\n") == kChunk);
        CHECK(eval(state, "local s = ppx.from_source('return 1', true, false)\n"
                          "return tostring(s:find('@sem') ~= nil)\n") == "true");

        // to_source needs the optional emitter seam.
        CHECK(contains(eval(state, "local ok, e = pcall(ppx.to_source, " + quote(kChunk) +
                                   ")\nreturn tostring(ok) .. '|' .. tostring(e)\n"),
                       "no S-expression source emitter is installed"));
    }

    // --- to_source through the emitter seam ---------------------------------
    {
        State state;
        CHECK(state.register_function(stdlib::ppx::kEmitSource, &fake_emitter));
        CHECK(eval(state, "return ppx.to_source(" + quote(kChunk) + ")") == "return 'emitted'");
        // validate now also runs the emitter.
        CHECK(eval(state, "return tostring(ppx.validate(" + quote(kChunk) + "))") == "true");
    }

    // --- real subprocess adapter (development-only) -------------------------
#if defined(CCAMR_TEST_HAS_PPX_PROCESS)
    {
        State state;
        stdlib::install_host_policy(state, process_policy());
        const bool installed = ccamr_tool::install_ppx_process(state);
        CHECK(installed);
        if (installed) {
            if (::access("/bin/cat", X_OK) == 0) {
                CHECK(eval(state, "return ppx.rewrite(" + quote(kChunk) + ", '/bin/cat')") ==
                      kChunk);
            }
            if (::access("/bin/false", X_OK) == 0) {
                const std::string result = eval(state, "local ok, e = pcall(ppx.rewrite, " +
                                                           quote(kChunk) +
                                                           ", '/bin/false')\n"
                                                           "return tostring(ok) .. '|' .. tostring(e)\n");
                CHECK(contains(result, "false|"));
                CHECK(contains(result, "exited with status 1"));
            }
            if (::access("/bin/ls", X_OK) == 0) {
                const std::string result =
                    eval(state, "local ok, e = pcall(ppx.rewrite, " + quote(kChunk) +
                                   ", '/bin/ls', '/nonexistent-ccamr-ppx')\n"
                                   "return tostring(ok) .. '|' .. tostring(e)\n");
                CHECK(contains(result, "false|"));
                CHECK(contains(result, "exited with status 2"));
                CHECK(contains(result, "stderr:"));
            }
        }
    }
#else
    std::fprintf(stderr, "note: tools/ppx_process.hpp not on the include path; "
                         "real-subprocess test skipped\n");
#endif

    if (failures != 0) {
        std::fprintf(stderr, "%d ppx check(s) failed\n", failures);
        return 1;
    }
    std::printf("ppx tests passed\n");
    return 0;
}
