#pragma once

// Use the individually implemented backends: simdette's umbrella currently
// includes incomplete AVX and AVX-512 implementations even when not enabled.
#include <simdette/arch/scalar/register.hpp>
#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
#include <simdette/arch/x86/sse.hpp>
#endif

namespace firestone::compute {

// Compile-time selection only: compile for an ISA supported by the host.
// The scalar backend is used on targets without SSE.
struct SIMD {
#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
    using architecture = simdette::sse;
#else
    using architecture = simdette::scalar;
#endif
    using batch = simdette::batch<float, architecture>;
    static constexpr std::size_t width = simdette::detail::batch_width_v<float, architecture>;
};

} // namespace firestone::compute
