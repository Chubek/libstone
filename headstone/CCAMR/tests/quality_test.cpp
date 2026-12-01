// Quality gate: malformed/adversarial inputs, limit enforcement, deterministic
// repeats and no crash. Uses only the documented top-level API.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <ccamr/ccamr.hpp>

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <variant>
#include <vector>

using namespace ccamr;

namespace {

std::string render(const Value& value) {
    const auto& storage = value.storage();
    if (std::holds_alternative<std::monostate>(storage)) return "nil";
    if (const auto* b = std::get_if<bool>(&storage)) return *b ? "true" : "false";
    if (const auto* i = std::get_if<std::int64_t>(&storage)) return "int:" + std::to_string(*i);
    if (const auto* d = std::get_if<double>(&storage)) return "float:" + std::to_string(*d);
    if (const auto* s = std::get_if<std::string>(&storage)) return "string:" + *s;
    return "unknown";
}

bool rejects(const std::string& source, Limits limits = {}) {
    try {
        (void)run(source, limits);
        return false;
    } catch (const Error&) {
        return true;
    } catch (const std::exception&) {
        return true;
    }
}

std::string error_message(const std::string& source, Limits limits = {}) {
    try {
        (void)run(source, limits);
    } catch (const std::exception& error) {
        return error.what();
    }
    return "";
}

std::string error_location(const std::string& source, Limits limits = {}) {
    try {
        (void)run(source, limits);
    } catch (const Error& error) {
        const Span where = error.where();
        return std::to_string(where.begin.line) + ":" + std::to_string(where.begin.column) +
               " " + error.what();
    } catch (const std::exception& error) {
        return std::string("non-ccamr: ") + error.what();
    }
    return "";
}

bool accepts(const std::string& source, Limits limits = {}) {
    try {
        (void)run(source, limits);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

// Deterministic xorshift: adversarial byte soup without depending on the host
// standard library's random engine or on wall-clock time.
std::uint64_t next_random(std::uint64_t& state) {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state;
}

}  // namespace

int main() {
    const std::vector<std::string> malformed = {
        "return )",
        "return 1 +",
        "return 'unterminated",
        "return \"unterminated",
        "local = 1",
        "@@",
        "return 0x",
        "return 0xG",
        "return 0x1p",
        "return 0b101",
        "return 1e",
        "return 1e+",
        "return 1.2.3",
        "return 1..2",
        "return 1_000",
        "--[[ unterminated",
        "return (",
        "return 1\r\nreturn 2",
        std::string("return \0 1", 9),
        std::string("\xff\xfe\x00return 1", 11),
    };
    for (const auto& source : malformed) {
        assert(rejects(source));
        // Repeating the same malformed input must produce the same diagnostic.
        const std::string first = error_message(source);
        for (int i = 0; i < 3; ++i) assert(error_message(source) == first);
    }

    // Malformed library input is a clean ccamr::Error, never a crash or a
    // silently accepted value. These are the same classes the conformance
    // corpus observes (malformed pattern, string.pack/unpack/packsize).
    {
        const std::vector<std::string> malformed_patterns = {
            "return string.find('x', '%')",
            "return string.find('x', '[a')",
            "return string.match('x', '%b')",
            "return string.match('x', '%f')",
            "return string.gsub('x', '[%a', 'y')",
            "return string.gsub('x', '%', 'y')",
        };
        for (const auto& source : malformed_patterns) {
            assert(rejects(source));
            assert(!error_message(source).empty());
        }
        const std::vector<std::string> malformed_pack = {
            "return string.pack('w', 1)",
            "return string.pack('c0', 'abc')",
            "return string.pack('i4', 2^40)",
            "return string.pack('I3', -1)",
            "return string.unpack('i4', 'ab')",
            "return string.unpack('i4', string.pack('i4', 1), 9)",
            "return string.packsize('z')",
            "return string.packsize('s')",
        };
        for (const auto& source : malformed_pack) {
            assert(rejects(source));
            assert(!error_message(source).empty());
        }
        // Valid counterparts still work and the malformed diagnostics repeat.
        assert(accepts("local s = string.pack('<i4I4d', -2, 7, 1.5);"
                       "local a, b, c = string.unpack('<i4I4d', s); return a + b + c > 0"));
        // Lua 5.4's `posrelatI` maps an initial position of 0 to 1, so this is a
        // valid call that returns the first value and the next position.
        assert(accepts("local a, b = string.unpack('i4', string.pack('i4', 1), 0);"
                       "return a == 1 and b == 5"));
        assert(accepts("return string.find('abc123', '%d+')"));
        const std::string bad = "return string.pack('w', 1)";
        const std::string first = error_message(bad);
        for (int i = 0; i < 3; ++i) assert(error_message(bad) == first);
    }

    // Deeply nested but syntactically plausible input must hit Limits, not the
    // host stack.
    std::string nested = "return ";
    nested.append(4000, '(');
    nested += '1';
    nested.append(4000, ')');
    assert(rejects(nested));

    // Limit enforcement across every documented budget.
    {
        Limits limits;
        limits.source_bytes = 4;
        assert(rejects("return 12345", limits));
    }
    {
        Limits limits;
        limits.tokens = 0;
        assert(rejects("return 1", limits));
    }
    {
        Limits limits;
        limits.nesting = 1;
        assert(rejects("return 1 + 2", limits));
    }
    {
        Limits limits;
        limits.nesting = 4;
        assert(accepts("return 1 + 2 + 3 + 4", limits));
        (void)parse("return t.a.b.c", limits);
        for (const char* source : {"return 1 + 2 + 3 + 4 + 5", "return t.a.b.c.d",
                                   "return (1 + 2 + 3) + 4"}) {
            bool hit_limit = false;
            try {
                (void)parse(source, limits);
            } catch (const Error& error) {
                hit_limit = error.category() == ErrorCategory::limit;
            }
            assert(hit_limit);
        }
    }
    {
        Limits limits;
        limits.locals = 0;
        assert(rejects("local x = 1", limits));
    }
    {
        Limits limits;
        limits.instructions = 0;
        assert(rejects("return 1", limits));
    }
    {
        Limits limits;
        limits.stack = 1;
        assert(rejects("return 1 + 1 + 1 + 1", limits));
    }

    // Determinism: identical valid inputs produce identical values and types.
    const std::vector<std::string> valid = {
        "return 0",
        "return 1 + 2 * 3",
        "return 9223372036854775807 + 1",
        "return 5 / 2",
        "return -7",
        "return type('x')",
        "return true",
        "return nil",
    };
    for (const auto& source : valid) {
        const std::string first = render(run(source));
        for (int i = 0; i < 3; ++i) assert(render(run(source)) == first);
    }

    // Adversarial limits must not make valid input crash or hang.
    Limits tiny;
    tiny.source_bytes = 64;
    tiny.tokens = 64;
    tiny.nesting = 8;
    tiny.instructions = 64;
    tiny.stack = 8;
    tiny.locals = 8;
    for (const auto& source : valid) {
        try {
            (void)run(source, tiny);
        } catch (const Error&) {
        }
    }

    // Exact boundary: a source of N bytes is accepted at source_bytes == N and
    // rejected one byte below it. Boundaries are inclusive, not approximate.
    {
        const std::string source = "return 1";
        Limits exact;
        exact.source_bytes = source.size();
        assert(accepts(source, exact));
        exact.source_bytes = source.size() - 1;
        assert(rejects(source, exact));
    }

    // Additive lexer budgets behave the same way: one byte below the literal
    // size is rejected, exactly at the size is accepted.
    {
        const std::string literal = "return \"" + std::string(64, 'a') + "\"";
        Limits exact;
        exact.string_bytes = 64;
        assert(accepts(literal, exact));
        exact.string_bytes = 63;
        assert(rejects(literal, exact));
        const std::string comment = "--[[" + std::string(64, 'a') + "]]\nreturn 1";
        // The comment budget counts the raw comment bytes; the precise
        // delimiter accounting is an implementation detail, so test clearly
        // below and clearly above it rather than pinning an off-by-N edge.
        exact.comment_bytes = 8;
        assert(rejects(comment, exact));
        exact.comment_bytes = 1u << 20u;
        assert(accepts(comment, exact));
    }
    {
        Limits level;
        level.long_bracket_level = 1;
        assert(accepts("return [=[x]=]", level));
        assert(rejects("return [==[x]==]", level));
    }

    // Adversarial but bounded generator shapes: each must either execute or
    // raise ccamr::Error; none may terminate, hang past the test timeout or
    // recurse into the host stack.
    const std::vector<std::string> adversarial = [] {
        std::vector<std::string> cases;
        cases.push_back("return " + std::string(4000, '(') + "1" + std::string(4000, ')'));
        cases.push_back("local t = " + std::string(200, '{') + std::string(200, '}'));
        std::string chain = "return 1";
        for (int i = 0; i < 2000; ++i) chain += "+1";
        cases.push_back(chain);
        std::string empty_statements;
        for (int i = 0; i < 20000; ++i) empty_statements += ";";
        cases.push_back(empty_statements + "return 1");
        std::string long_name(4096, 'x');
        cases.push_back("local " + long_name + " = 1; return " + long_name);
        cases.push_back("return \"" + std::string(4096 * 4, '\\') + "\"");
        cases.push_back("return [==[" + std::string(5000, 'a'));
        cases.push_back("return 0x" + std::string(4096, 'f'));
        cases.push_back("return \"\\u{110000}\"");
        cases.push_back("--[[" + std::string(100000, '['));
        cases.push_back(std::string("{\0}", 3));
        cases.push_back(std::string("\xff", 1));
        return cases;
    }();
    for (const auto& source : adversarial) {
        // Exceeding a bound is a correct outcome; crashing or hanging is not.
        (void)accepts(source);
    }

    // Boundary value zero for every documented budget: a limit of 0 must be
    // enforced rather than treated as "unlimited" for any field.
    {
        struct Case {
            std::size_t Limits::*field;
            const char* source;
        };
        const Case cases[] = {
            {&Limits::source_bytes, "return 1"}, {&Limits::tokens, "return 1"},
            {&Limits::nesting, "return (1)"},  {&Limits::instructions, "return 1"},
            {&Limits::stack, "return 1"},       {&Limits::locals, "local x = 1"},
            {&Limits::string_bytes, "return 'x'"},
            {&Limits::comment_bytes, "-- c\nreturn 1"},
            {&Limits::long_bracket_level, "return [=[x]=]"},
        };
        for (const auto& item : cases) {
            Limits zero;
            zero.*item.field = 0;
            assert(rejects(item.source, zero));
        }
    }

    // Exact-fit limit boundaries: for every documented budget the smallest
    // accepted value must be honoured and one below must be rejected. The
    // exact number is derived by probing, so lowering the IR cannot silently
    // turn this into an untested constant.
    {
        struct Case {
            std::size_t Limits::*field;
            const char* source;
            std::size_t max;
        };
        const Case cases[] = {
            {&Limits::source_bytes, "return 1", 16},
            {&Limits::tokens, "return 1", 8},
            {&Limits::nesting, "return (1)", 8},
            {&Limits::instructions, "return 1", 8},
            {&Limits::stack, "return 1 + 2", 8},
            {&Limits::locals, "local x = 1; return x", 8},
            {&Limits::string_bytes, "return 'xxxx'", 8},
            {&Limits::comment_bytes, "-- 1234\nreturn 1", 12},
            {&Limits::long_bracket_level, "return [=[x]=]", 4},
        };
        for (const auto& item : cases) {
            std::size_t accepted = 0;
            bool found = false;
            for (std::size_t n = 0; n <= item.max; ++n) {
                Limits limits;
                limits.*item.field = n;
                if (accepts(item.source, limits)) {
                    accepted = n;
                    found = true;
                    break;
                }
            }
            assert(found);
            assert(accepted > 0);
            Limits below;
            below.*item.field = accepted - 1;
            assert(rejects(item.source, below));
        }
    }

    // Deterministic repeats: successful values, error text and error spans are
    // identical across repeated runs of the same input.
    {
        const std::string source =
            "local t = {1, 2, 3}; local s = 0; for i = 1, #t do s = s + t[i] end; return s";
        const std::string first = render(run(source));
        for (int i = 0; i < 5; ++i) assert(render(run(source)) == first);
        const std::string bad = "local x = 1;\nreturn )";
        const std::string bad_first = error_location(bad);
        assert(!bad_first.empty());
        for (int i = 0; i < 5; ++i) assert(error_location(bad) == bad_first);
    }

    // Deterministic bounded byte-soup fuzz: fixed seed, fixed corpus, bounded
    // input and limits. Every iteration must return or raise ccamr::Error.
    {
        const char alphabet[] =
            "abcdefghijklmnopqrstuvwxyz0123456789+-*/%^#~&|<>=\"'\\(){}[];:,."
            " \n\t\0\xff";
        const std::size_t alphabet_size = sizeof(alphabet) - 1;
        std::uint64_t state = 0x9e3779b97f4a7c15ull;
        Limits bounds;
        bounds.source_bytes = 256;
        bounds.tokens = 256;
        bounds.nesting = 16;
        bounds.instructions = 256;
        bounds.stack = 32;
        bounds.locals = 16;
        for (int iteration = 0; iteration < 750; ++iteration) {
            const std::size_t length = static_cast<std::size_t>(next_random(state) % 128u);
            std::string input;
            input.reserve(length);
            for (std::size_t i = 0; i < length; ++i) {
                input.push_back(alphabet[next_random(state) % alphabet_size]);
            }
            (void)accepts(input, bounds);
        }
    }

    std::cout << "quality tests passed\n";
    return 0;
}
