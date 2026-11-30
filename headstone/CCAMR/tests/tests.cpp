// Stable smoke suite over CCAMR's documented top-level API only.
// This file intentionally avoids asserting that unimplemented language
// features are rejected: the completion phases are expected to implement
// keywords, long comments, tables, functions, loops and the rest.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <ccamr/ccamr.hpp>

#include <cassert>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <variant>

int other_translation_unit();

using namespace ccamr;

static std::int64_t integer(const Value& value) {
    assert(std::holds_alternative<std::int64_t>(value.storage()));
    return std::get<std::int64_t>(value.storage());
}

static double number(const Value& value) {
    assert(std::holds_alternative<double>(value.storage()));
    return std::get<double>(value.storage());
}

static bool throws_error(const std::string& source, Limits limits = {}) {
    try {
        (void)run(source, limits);
        return false;
    } catch (const Error&) {
        return true;
    } catch (const std::exception&) {
        return true;
    }
}

int main() {
    // Multi-translation-unit link / ODR check.
    assert(other_translation_unit() == 0);

    // Arithmetic, locals, unary minus and calls into the standard library.
    assert(integer(run("local x = 5; local y = x + 2; return math.abs(-y) * 6")) == 42);
    assert(integer(run("return 10 - 3 - 2")) == 5);
    assert(integer(run("return -2 * 3 + 9")) == 3);
    assert(number(run("return 5 / 2")) == 2.5);
    assert(std::get<std::string>(run("return type('hello')").storage()) == "string");

    // Truthiness and the no-value result of an assignment-only chunk.
    assert(!run("return false").truthy());
    assert(!run("return nil").truthy());
    assert(run("return 0").truthy());
    assert(std::holds_alternative<std::monostate>(run("local x = 1").storage()));

    // Lua integers are 64-bit and wrap on overflow.
    assert(integer(run("return 9223372036854775807 + 1")) ==
           std::numeric_limits<std::int64_t>::min());
    assert(integer(run("return math.abs(0 - 9223372036854775807 - 1)")) ==
           std::numeric_limits<std::int64_t>::min());

    // parse / compile / VM are public entry points.
    {
        const Chunk chunk = parse("return 42");
        (void)chunk;  // parsing must not throw; AST layout is internal
    }
    {
        const Program program = compile("return 42");
        assert(integer(VM().execute(program)) == 42);
    }

    // Malformed source must raise ccamr::Error, never terminate the process.
    for (const auto* bad : {"return )", "return 1 +", "return 'unterminated",
                            "local =", "return \"unterminated"}) {
        assert(throws_error(bad));
    }

    // Limits are enforced rather than silently ignored.
    {
        Limits limits;
        limits.source_bytes = 8;
        assert(throws_error("return 1 + 2 + 3 + 4", limits));
    }
    {
        // Left-associative chains are iterative; syntactic nesting is the
        // bounded dimension. Eleven nested parentheses exceed a limit of 8.
        Limits limits;
        limits.nesting = 8;
        assert(throws_error("return (((((((((((1)))))))))))", limits));
    }
    {
        Limits limits;
        limits.tokens = 2;
        assert(throws_error("return 1 + 2", limits));
    }

    // Backend status is honest: reference VM and the architecture-neutral
    // VMWeave tape prototype are available; native code generation is not.
    assert(backend_status({Backend::reference_vm, Architecture::amd64, ""}).available);
    {
        const BackendStatus vmweave =
            backend_status({Backend::vmweave, Architecture::riscv64, ""});
        assert(vmweave.available);
        assert(vmweave.readiness == Readiness::prototype);
        assert(!vmweave.blockers.empty());
    }
    assert(!backend_status({Backend::native, Architecture::aarch64, ""}).available);

    std::cout << "CCAMR tests passed\n";
    return 0;
}
