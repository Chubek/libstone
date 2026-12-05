#ifndef DYNAMO_BITVEC_REF_HPP
#define DYNAMO_BITVEC_REF_HPP

// ===========================================================================
// bitvec_ref.hpp — independent reference implementation of the NORMATIVE
// bit-vector semantics in docs/17-bitvector-semantics.md
// (protocol dynamo.semantic-model/v1, §1-§6 and the exhaustive tables in §11).
//
// Independent by construction:
//   * it is derived from the written specification, not from `sem::eval`;
//   * it does NOT include or call semantic.hpp and has no other Dynamo
//     dependency (standard library only);
//   * it operates on plain (uint64_t bits, unsigned width) pairs, so W03's
//     oracle and W04's SMT encoder can be cross-checked against it without
//     sharing the canonical evaluator's implementation.
//
// Division/remainder return std::nullopt for the normative trap case (divisor
// 0); every other function is total. The exhaustive width-1..4 tables and the
// 8/16/32/64 boundary set in docs/17 §11-§12 are asserted against this file by
// host/tests/semantic_vectors_test.cpp.
//
// Everything here is UB-free:
//   * every result is masked to its declared width;
//   * arithmetic is unsigned (wrap) and then masked — no signed overflow;
//   * shifts are guarded by `s < w <= 64` — no shift-by-width / negative shift;
//   * arithmetic right shift is implemented with unsigned operations only;
//   * signed division handles the `min_w / -1` overflow case explicitly before
//     performing any signed division.
// ===========================================================================

#include <cstdint>
#include <limits>
#include <optional>

namespace dynamo {
namespace bitvec_ref {

// ---------------------------------------------------------------------------
// §1 Values and widths
// ---------------------------------------------------------------------------

// mask(w) = 2^w - 1 for 1 <= w <= 64; mask(0) = 0 (defensive, unused).
inline std::uint64_t mask(unsigned w) {
    if (w >= 64) return ~std::uint64_t{0};
    if (w == 0) return 0;
    return (std::uint64_t{1} << w) - 1;
}

// Two's-complement interpretation of the low `w` bits as a signed 64-bit value.
inline std::int64_t sext_to_i64(std::uint64_t bits, unsigned w) {
    if (w == 0) return 0;
    if (w >= 64) return static_cast<std::int64_t>(bits);
    const std::uint64_t m = mask(w);
    const std::uint64_t b = bits & m;
    const std::uint64_t sign = std::uint64_t{1} << (w - 1);
    if (b & sign) return static_cast<std::int64_t>(b | ~m);
    return static_cast<std::int64_t>(b);
}

inline bool is_negative(std::uint64_t bits, unsigned w) {
    if (w == 0 || w > 64) return false;
    return (bits & (std::uint64_t{1} << (w - 1))) != 0;
}

inline unsigned sign_bit_index(unsigned w) { return w == 0 ? 0 : w - 1; }

inline std::uint64_t mask_to(std::uint64_t bits, unsigned w) { return bits & mask(w); }

// ---------------------------------------------------------------------------
// §2 Arithmetic and bitwise (modular, UB-free)
// ---------------------------------------------------------------------------

inline std::uint64_t add(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    return ((a & m) + (b & m)) & m;   // unsigned wrap, then mask
}
inline std::uint64_t sub(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    return ((a & m) - (b & m)) & m;
}
inline std::uint64_t mul(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    return ((a & m) * (b & m)) & m;
}
inline std::uint64_t bit_and(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    return (a & b) & m;
}
inline std::uint64_t bit_or(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    return (a | b) & m;
}
inline std::uint64_t bit_xor(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    return (a ^ b) & m;
}
inline std::uint64_t bit_not(std::uint64_t a, unsigned w) {
    const std::uint64_t m = mask(w);
    return (~a) & m;
}
inline std::uint64_t neg(std::uint64_t a, unsigned w) {
    const std::uint64_t m = mask(w);
    return (~(a & m) + 1) & m;        // two's-complement negation, no UB
}

// §2 selection: choose `t` iff the condition's bit pattern is non-zero. The
// chosen value is returned unchanged — select performs no widening, so `t`/`f`
// are supplied already at their own declared widths (docs/17 §2).
inline std::uint64_t select(std::uint64_t cond, std::uint64_t t, std::uint64_t f) {
    return cond != 0 ? t : f;
}

// ---------------------------------------------------------------------------
// §5 Shifts (SATURATING shift amount)
//
// `b` is the shift amount as an unsigned number at the OPERATION width `w`;
// `w` is the node's declared width (docs/17 §13, §15), never the shifted
// operand's own width. `shift_amount` below is this file's independent
// transcription of the normative conversion `raw mod 2^w` (semantic.hpp's
// `sem::shift_amount` is the canonical source; host/tests/width_discipline_test
// .cpp pins that the two agree for every amount in 0..2^16-1 at widths
// 1..16 and for boundary amounts at 32/64 bits).
//
// On the non-saturating branch s < w <= 64, so the C++ shift is always
// defined. Arithmetic right shift is expressed with unsigned ops only:
//   fill = mask(w) ^ (mask(w) >> s)   (the top s bits of width w)
//   ashr = (a >> s) | fill            when the sign bit is set, else a >> s.
// ---------------------------------------------------------------------------

// The one conversion: the amount is reduced modulo 2^w, exactly like every
// other operand (docs/17 §13). It is NOT taken modulo w.
inline std::uint64_t shift_amount(std::uint64_t raw, unsigned w) {
    return raw & mask(w);
}

inline std::uint64_t shl(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    const std::uint64_t s = shift_amount(b, w);
    if (s >= w) return 0;
    return ((a & m) << static_cast<unsigned>(s)) & m;
}
inline std::uint64_t lshr(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    const std::uint64_t s = shift_amount(b, w);
    if (s >= w) return 0;
    return (a & m) >> static_cast<unsigned>(s);
}
inline std::uint64_t ashr(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    const std::uint64_t s = shift_amount(b, w);
    const bool neg = is_negative(a, w);
    if (s >= w) return neg ? m : 0;
    const std::uint64_t v = a & m;
    if (!neg) return v >> static_cast<unsigned>(s);
    const std::uint64_t fill = m ^ (m >> static_cast<unsigned>(s));
    return (v >> static_cast<unsigned>(s)) | fill;
}

// ---------------------------------------------------------------------------
// §6 Division and remainder
//
// Divisor 0 is a normative TRAP -> std::nullopt (the evaluator sets
// MachineState.trapped and yields undefined).
// Signed overflow min_w / -1 is DEFINED by two's-complement wraparound:
//   sdiv -> min_w, srem -> 0.
// ---------------------------------------------------------------------------

// min_w as a bit pattern: only the sign bit set.
inline std::uint64_t signed_min(unsigned w) {
    if (w == 0) return 0;
    return std::uint64_t{1} << (w - 1);
}

inline std::optional<std::uint64_t> udiv(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    const std::uint64_t av = a & m, bv = b & m;
    if (bv == 0) return std::nullopt;             // trap
    return av / bv;
}
inline std::optional<std::uint64_t> urem(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    const std::uint64_t av = a & m, bv = b & m;
    if (bv == 0) return std::nullopt;             // trap
    return av % bv;
}
inline std::optional<std::uint64_t> sdiv(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    const std::uint64_t av = a & m, bv = b & m;
    if (bv == 0) return std::nullopt;             // trap
    const std::int64_t sa = sext_to_i64(av, w);
    const std::int64_t sb = sext_to_i64(bv, w);
    // min_w / -1 : defined wraparound, handled before the division.
    const std::int64_t minw =
        (w >= 64) ? std::numeric_limits<std::int64_t>::min()
                  : -static_cast<std::int64_t>(std::uint64_t{1} << (w - 1));
    if (sa == minw && sb == -1) return signed_min(w);
    return static_cast<std::uint64_t>(sa / sb) & m;
}
inline std::optional<std::uint64_t> srem(std::uint64_t a, std::uint64_t b, unsigned w) {
    const std::uint64_t m = mask(w);
    const std::uint64_t av = a & m, bv = b & m;
    if (bv == 0) return std::nullopt;             // trap
    const std::int64_t sa = sext_to_i64(av, w);
    const std::int64_t sb = sext_to_i64(bv, w);
    const std::int64_t minw =
        (w >= 64) ? std::numeric_limits<std::int64_t>::min()
                  : -static_cast<std::int64_t>(std::uint64_t{1} << (w - 1));
    if (sa == minw && sb == -1) return std::uint64_t{0};  // defined remainder
    return static_cast<std::uint64_t>(sa % sb) & m;
}

// ---------------------------------------------------------------------------
// §3 Comparisons (operate at the OPERAND width ow, never the result width)
//
// The result is a predicate: 0 or 1 (zero-extended to the declared result
// width by the caller; the reference returns the raw 0/1 predicate).
// ---------------------------------------------------------------------------

inline std::uint64_t eq(std::uint64_t a, std::uint64_t b, unsigned ow) {
    std::uint64_t m = mask(ow);
    return ((a & m) == (b & m)) ? 1u : 0u;
}
inline std::uint64_t ne(std::uint64_t a, std::uint64_t b, unsigned ow) {
    std::uint64_t m = mask(ow);
    return ((a & m) != (b & m)) ? 1u : 0u;
}
inline std::uint64_t ult(std::uint64_t a, std::uint64_t b, unsigned ow) {
    std::uint64_t m = mask(ow);
    return ((a & m) < (b & m)) ? 1u : 0u;
}
inline std::uint64_t ule(std::uint64_t a, std::uint64_t b, unsigned ow) {
    std::uint64_t m = mask(ow);
    return ((a & m) <= (b & m)) ? 1u : 0u;
}
inline std::uint64_t ugt(std::uint64_t a, std::uint64_t b, unsigned ow) {
    std::uint64_t m = mask(ow);
    return ((a & m) > (b & m)) ? 1u : 0u;
}
inline std::uint64_t uge(std::uint64_t a, std::uint64_t b, unsigned ow) {
    std::uint64_t m = mask(ow);
    return ((a & m) >= (b & m)) ? 1u : 0u;
}
inline std::uint64_t slt(std::uint64_t a, std::uint64_t b, unsigned ow) {
    return (sext_to_i64(a, ow) < sext_to_i64(b, ow)) ? 1u : 0u;
}
inline std::uint64_t sle(std::uint64_t a, std::uint64_t b, unsigned ow) {
    return (sext_to_i64(a, ow) <= sext_to_i64(b, ow)) ? 1u : 0u;
}
inline std::uint64_t sgt(std::uint64_t a, std::uint64_t b, unsigned ow) {
    return (sext_to_i64(a, ow) > sext_to_i64(b, ow)) ? 1u : 0u;
}
inline std::uint64_t sge(std::uint64_t a, std::uint64_t b, unsigned ow) {
    return (sext_to_i64(a, ow) >= sext_to_i64(b, ow)) ? 1u : 0u;
}

// ---------------------------------------------------------------------------
// §4 Conversions
// ---------------------------------------------------------------------------

// Keep the source's low src_w bits, zero-extend to dst_w.
inline std::uint64_t zext(std::uint64_t bits, unsigned src_w, unsigned dst_w) {
    return (bits & mask(src_w)) & mask(dst_w);
}

// GENUINE sign extension from src_w to dst_w (two's complement).
inline std::uint64_t sext(std::uint64_t bits, unsigned src_w, unsigned dst_w) {
    if (src_w == 0 || src_w > 64) return 0;
    const std::uint64_t src = bits & mask(src_w);
    const std::uint64_t extended =
        is_negative(src, src_w) ? (src | ~mask(src_w)) : src;
    return extended & mask(dst_w);
}

// Keep the low dst_w bits of the source (source first reduced to src_w).
inline std::uint64_t trunc(std::uint64_t bits, unsigned src_w, unsigned dst_w) {
    return (bits & mask(src_w)) & mask(dst_w);
}

// Reinterpretation: no numeric change, just the low dst_w bits.
inline std::uint64_t bitcast(std::uint64_t bits, unsigned src_w, unsigned dst_w) {
    return (bits & mask(src_w)) & mask(dst_w);
}

} // namespace bitvec_ref
} // namespace dynamo

#endif // DYNAMO_BITVEC_REF_HPP
