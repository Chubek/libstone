#ifndef REGEXPPC_RUNTIME_HPP
#define REGEXPPC_RUNTIME_HPP
#include <cstddef>
#include <cstdint>
#include <xsimd/xsimd.hpp>

namespace regexppc {
// Only complete batches inside [p, end) are loaded; the tail is scalar.
inline const unsigned char* skip_run(const unsigned char* p, const unsigned char* end,
                                      unsigned char lo, unsigned char hi) {
    using batch = xsimd::batch<std::uint8_t>;
    if (lo == 0 && hi == 255) return end;
    const batch lower(lo), upper(hi);
    while (static_cast<std::size_t>(end - p) >= batch::size) {
        auto bytes = batch::load_unaligned(p);
        auto outside = (bytes < lower) | (bytes > upper);
        if (xsimd::any(outside)) {
            // xsimd masks place lane zero in the least significant bit.
            // For unusually wide batches, keep the scalar fallback.
            if constexpr (batch::size <= 64) {
                std::uint64_t mask = outside.mask();
#if defined(__GNUC__) || defined(__clang__)
                return p + __builtin_ctzll(mask);
#else
                std::size_t index = 0;
                while ((mask & 1) == 0) { mask >>= 1; ++index; }
                return p + index;
#endif
            }
            break;
        }
        p += batch::size;
    }
    while (p < end && *p >= lo && *p <= hi) ++p;
    return p;
}
}
#endif
