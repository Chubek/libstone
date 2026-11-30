#pragma once
/// Helpers shared by the two translation units of `tests/embed_test.cpp`.
///
/// The same header is compiled into the main test unit and into a second unit
/// (see `tests/embed_test.cpp` and `docs/embedding.md`) so that inline
/// definitions, the C ABI wrappers and the per-state API are checked for ODR
/// safety and cross-unit agreement.
///
/// This header never defines the frozen VM seams. When the VM owner's `vm.hpp`
/// is not linked in (as in this isolated worktree) the seam-consuming paths are
/// compiled by the test unit under `CCAMR_EMBED_TEST_FAKE_SEAMS`, which supplies
/// a deliberately trivial stand-in executor. That macro must never be defined
/// together with a real `vm.hpp` definition.

#include "ccamr/ccamr_c.h"
#include "ccamr/embed.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <variant>

namespace embed_test {

inline void require(bool condition, const char* what) {
    if (!condition) {
        std::fprintf(stderr, "FAILED: %s\n", what);
        std::exit(1);
    }
}

/// Adds its integer arguments. Raises `runtime` for anything else.
inline ccamr::Value native_sum(ccamr::State&, std::span<const ccamr::Value> args, ccamr::Span where) {
    std::int64_t total = 0;
    for (const ccamr::Value& value : args) {
        const auto* integer = std::get_if<std::int64_t>(&value.storage());
        if (integer == nullptr) ccamr::raise(ccamr::ErrorKind::runtime, where, "native_sum: integer expected");
        total = ccamr::wrap_add(total, *integer);
    }
    return ccamr::Value(total);
}

/// Always raises. Used to prove errors are trapped and reported, not leaked.
inline ccamr::Value native_boom(ccamr::State&, std::span<const ccamr::Value> args, ccamr::Span where) {
    (void)args;
    ccamr::raise(ccamr::ErrorKind::unsupported, where, "native_boom always fails");
}

/// Calls itself through the protected-call seam until `Limits::stack` stops it.
inline ccamr::Value native_recurse(ccamr::State& state, std::span<const ccamr::Value> args, ccamr::Span where) {
    (void)args;
    ccamr::EmbedResult inner = ccamr::call(state, native_recurse, nullptr, 0, where);
    if (!inner.ok()) return ccamr::Value(std::string(inner.status_text()));
    return inner.value;
}

/// Deterministic fingerprint of a state's registry and globals, used to prove
/// that states are isolated and that both translation units see the same
/// definitions.
inline std::size_t state_fingerprint(const ccamr::State& state) {
    std::size_t hash = 1469598103934665603ull;
    auto mix = [&hash](std::string_view text) {
        hash ^= text.size();
        hash *= 1099511628211ull;
        for (char c : text) {
            hash ^= static_cast<unsigned char>(c);
            hash *= 1099511628211ull;
        }
    };
    for (const std::string& name : state.global_names()) mix(name);
    for (const std::string& name : state.libraries().names()) mix(name);
    return hash;
}

/// Address of an inline function; identical in every translation unit when the
/// header is ODR-safe.
inline const void* probe_address() {
    return reinterpret_cast<const void*>(static_cast<std::size_t (*)(const ccamr::State&)>(&state_fingerprint));
}

inline ccamr::StateOptions tight_options() {
    ccamr::StateOptions options{};
    options.limits.instructions = 1;
    options.limits.nesting = 2;
    options.limits.tokens = 8;
    options.limits.stack = 4;
    options.limits.locals = 2;
    options.limits.source_bytes = 64;
    options.heap_budget = 4096;
    return options;
}

/// Checks that never need a linked VM: isolation, limits, registry, protected
/// calls, error spans and the C header's type surface.
int unit_a();
/// Second-unit checks; verifies cross-unit agreement of inline definitions.
int unit_b();
/// Address of an inline function as seen by the second translation unit.
const void* unit_b_probe();

}  // namespace embed_test
