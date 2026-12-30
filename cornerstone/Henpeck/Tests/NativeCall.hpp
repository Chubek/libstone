#pragma once
#include <cstdint>

namespace Henpeck::tests {

// Raw checked machine code has no Clang function-sanitizer preamble. Only
// the transfer across that ABI boundary is excluded from that one check.
template<class... Args>
#if defined(__clang__)
__attribute__((no_sanitize("function")))
#endif
std::uint64_t call_word_code(std::uint64_t (*function)(Args...), Args... args) {
    return function(args...);
}

}
