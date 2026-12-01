#pragma once
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Chubak Bidpaa <chubakbidpaa@riseup.net>
//
// Standalone, opt-in floating-point value layer. It deliberately includes only
// "arithmetic.hpp" (Integer / Rational) and "bitvector.hpp" (fixed-width
// BitVector) plus the C++17 standard library, and is NOT wired into
// smtlib2.hpp, theory.hpp or Session. It lives in its own namespace
// smtlib2::fp so it cannot collide with the other standalone theory headers.
// See the @implstring below.
#include "arithmetic.hpp"
#include "bitvector.hpp"
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <utility>
#include <vector>

namespace smtlib2::fp {

/// @implstring Bounded GROUND SMT-LIB floating-point fragment with an exact
/// IEEE-754 concrete value layer. This is NOT full QF_FP; it is a bounded,
/// decidable, honestly-incomplete ground fragment. It is standalone / opt-in:
/// nothing includes it from smtlib2.hpp, theory.hpp or Session.
///
/// Value layer. FpValue represents binary16 / binary32 / binary64 by three
/// arbitrary-precision Integers -- sign, biased exponent, fraction (mantissa)
/// -- plus a format tag. NO host `float` / `double` participates in any
/// semantic, arithmetic or conversion operation; everything is integer/bit
/// arithmetic. We support: decoding/encoding the raw interchange bit pattern
/// (also as a fixed-width BitVector), classification (zero / subnormal /
/// normal / infinite / NaN), conversion of a finite value to an exact Rational,
/// and round-to-nearest-even reconstruction from an exact dyadic value
/// (sign * M * 2^E with M a positive Integer). The supported value operations
/// are fp_add, fp_mul (correctly rounded, IEEE special-value rules for signed
/// zero, infinity, NaN, overflow, underflow), fp_convert (FP format -> FP
/// format, widening/narrowing, round-to-nearest-even, canonical NaN/inf/zero),
/// and comparison fp_compare / derived predicates (eq, le, lt, ge, gt,
/// distinct), where any comparison involving NaN is unordered.
///
/// OUT OF FRAGMENT (value layer): division, sqrt, remainder, fma, min/max,
/// rounding-mode choice, NaN payload propagation, to_integral, and conversions
/// to/from Int/Real/BV beyond the raw bit pattern. Only round-to-nearest-even
/// is implemented. NaN is a single canonical value (no payload).
///
/// Ground satisfiability. A problem is a CONJUNCTION of (optionally negated)
/// atomic comparisons over GROUND FP terms built from declared variables,
/// concrete constants, fp.add, fp.mul and fp.convert. There is no
/// disjunction, no quantifier, no theory combination and no non-ground
/// reasoning. Every variable ranges over a finite, caller-supplied domain of
/// representative bit patterns (the "bounded set"). solve_fp enumerates the
/// cartesian product of those domains in fixed lexicographic order under an
/// explicit work budget. A satisfying assignment yields `sat` with a model;
/// exhausting EVERY assignment with no model yields `unsat` with an
/// enumeration certificate.
///
/// UNKNOWN (distinct from errors) is returned for: work-budget exhaustion;
/// unsupported term kinds or predicates; format-mismatched add/mul operands or
/// comparisons; invalid formats, empty/mismatched domains, malformed term or
/// assertion indices (children not preceding parents), and any ill-sorted or
/// malformed construct. `unknown` never becomes sat/unsat. sat/unsat are never
/// fabricated: solve_fp commits to `sat` only after check_fp_model passes and
/// to `unsat` only after check_fp_certificate passes, each with a fresh,
/// independent budget.
///
/// Model checker. check_fp_model re-derives well-formedness, verifies every
/// model value is a member of its variable's declared domain, re-evaluates ALL
/// assertions against the model and requires them all to hold; it does not
/// trust solver state. It rejects bogus models (wrong arity, off-domain,
/// assertion-violating, budget-exhausted).
///
/// Certificate checker. An UNSAT certificate lists, in canonical assignment
/// order, one assertion index violated by each assignment. check_fp_certificate
/// reconstructs every assignment from the problem's domains (not the solver),
/// re-evaluates the cited assertion, requires it false, requires the entry
/// count to equal the number of assignments, and rejects missing, extra,
/// malformed, out-of-range or budget-exhausted certificates. Nonexhaustive
/// searches can therefore never masquerade as `unsat`.
///
/// Limits. Enumeration cost is the product of the domain sizes, bounded by the
/// work budget; the model and certificate checkers have their own budgets; the
/// caller must also bound input sizes. These values model IEEE-754 arithmetic
/// only -- architectural undefined behavior, unspecified values and
/// compiler-IR poison are distinct and unmodeled. Everything is C++17,
/// header-only, ODR-safe (all free functions inline, no global mutable state),
/// deterministic and per-instance, in the unique namespace smtlib2::fp.

enum class FpFormat { Float16, Float32, Float64 };
enum class FpStatus { sat, unsat, unknown };
enum class FpClass { zero, subnormal, normal, infinite, nan };
enum class FpCompare { less, equal, greater, unordered };

// sign in {0,1}; exponent in [0, 2^exp_bits-1]; mantissa in [0, 2^frac_bits-1].
struct FpValue {
    FpFormat format = FpFormat::Float32;
    Integer sign;       // 0 or 1
    Integer exponent;   // biased exponent field
    Integer mantissa;   // fraction field
};

namespace fp_detail {
struct Params {
    std::size_t exp_bits;   // 8 (binary32) / 11 (binary64)
    std::size_t frac_bits;  // 23 / 52
    int bias;               // 127 / 1023
    int max_exp_field;      // 2^exp_bits - 1  -> 255 / 2047
    int k_min;              // 1 - bias - frac_bits -> -149 / -1074
    int width;              // 32 / 64
};
inline bool valid_format(FpFormat f) {
    return f == FpFormat::Float16 || f == FpFormat::Float32 || f == FpFormat::Float64;
}
inline Params params(FpFormat f) {
    switch (f) {
    case FpFormat::Float16: return {5, 10, 15, 31, -24, 16};
    case FpFormat::Float32: return {8, 23, 127, 255, -149, 32};
    case FpFormat::Float64: return {11, 52, 1023, 2047, -1074, 64};
    }
    return {8, 23, 127, 255, -149, 32}; // unreachable for valid formats
}
inline bool same_bits(const FpValue& a, const FpValue& b) {
    return a.format == b.format && a.sign == b.sign &&
           a.exponent == b.exponent && a.mantissa == b.mantissa;
}
inline int cmp_magnitude(const Integer& ma, int ea, const Integer& mb, int eb) {
    const int e = ea < eb ? ea : eb;
    const Integer a = ma << static_cast<std::size_t>(ea - e);
    const Integer b = mb << static_cast<std::size_t>(eb - e);
    return a < b ? -1 : a > b ? 1 : 0;
}
} // namespace fp_detail

inline FpClass fp_classify(const FpValue& v) {
    const auto p = fp_detail::params(v.format);
    const Integer max_exp(p.max_exp_field);
    if (v.exponent == max_exp)
        return v.mantissa.is_zero() ? FpClass::infinite : FpClass::nan;
    if (v.exponent.is_zero())
        return v.mantissa.is_zero() ? FpClass::zero : FpClass::subnormal;
    return FpClass::normal;
}

inline bool fp_value_valid(const FpValue& v) {
    if (!fp_detail::valid_format(v.format)) return false;
    const auto p = fp_detail::params(v.format);
    if (v.sign.negative() || v.sign > Integer(1)) return false;
    if (v.exponent.negative() || v.exponent > Integer(p.max_exp_field)) return false;
    if (v.mantissa.negative() || v.mantissa.bit_length() > p.frac_bits) return false;
    return true;
}

// bits -> (sign, exponent, mantissa). Rejects out-of-range / negative patterns.
inline FpValue fp_from_bits(const Integer& bits, FpFormat f) {
    const auto p = fp_detail::params(f);
    if (bits.negative() || bits.bit_length() > static_cast<std::size_t>(p.width))
        throw std::domain_error("fp bit pattern out of range");
    const std::size_t sign_bit = static_cast<std::size_t>(p.width - 1);
    FpValue v;
    v.format = f;
    v.sign = Integer(bits.test_bit(sign_bit) ? 1 : 0);
    const Integer shifted = bits >> p.frac_bits;       // exponent bits + sign bit
    v.exponent = shifted - (v.sign << p.exp_bits);     // drop the sign bit
    v.mantissa = bits - (shifted << p.frac_bits);      // low frac_bits
    return v;
}

inline Integer fp_to_bits(const FpValue& v) {
    const auto p = fp_detail::params(v.format);
    return (v.sign << static_cast<std::size_t>(p.width - 1)) +
           (v.exponent << p.frac_bits) + v.mantissa;
}

// Exact fixed-width interchange helpers. These only re-package the raw bit
// pattern as a BitVector; they introduce no new floating-point semantics.
inline BitVector fp_to_bitvector(const FpValue& v) {
    const auto p = fp_detail::params(v.format);
    return BitVector(static_cast<std::size_t>(p.width), fp_to_bits(v));
}
inline FpValue fp_from_bitvector(const BitVector& b, FpFormat f) {
    if (!fp_detail::valid_format(f)) throw std::domain_error("invalid fp format");
    const auto p = fp_detail::params(f);
    if (b.width() != static_cast<std::size_t>(p.width))
        throw std::domain_error("fp bit-vector width mismatch");
    return fp_from_bits(b.unsigned_value(), f);
}

// Exact finite value as a reduced Rational. Returns false for inf / NaN.
inline bool fp_to_rational(const FpValue& v, Rational& out) {
    const FpClass c = fp_classify(v);
    if (c == FpClass::infinite || c == FpClass::nan) return false;
    if (c == FpClass::zero) { out = Rational(); return true; }
    const auto p = fp_detail::params(v.format);
    Integer m = v.mantissa;
    int e;
    if (c == FpClass::subnormal) {
        e = p.k_min;
    } else {
        m = (Integer(1) << p.frac_bits) + m;
        e = static_cast<int>(v.exponent.to_int64()) - p.bias - static_cast<int>(p.frac_bits);
    }
    Integer num = m, den(1);
    if (e >= 0) num = num << static_cast<std::size_t>(e);
    else den = Integer(1) << static_cast<std::size_t>(-e);
    if (v.sign == Integer(1)) num = -num;
    out = Rational(std::move(num), std::move(den));
    return true;
}

inline FpValue fp_zero(bool sign, FpFormat f) {
    FpValue v; v.format = f; v.sign = Integer(sign ? 1 : 0); return v;
}
inline FpValue fp_infinity(bool sign, FpFormat f) {
    const auto p = fp_detail::params(f);
    FpValue v; v.format = f; v.sign = Integer(sign ? 1 : 0);
    v.exponent = Integer(p.max_exp_field); return v;
}
inline FpValue fp_nan(FpFormat f) {
    const auto p = fp_detail::params(f);
    FpValue v; v.format = f; v.sign = Integer(0);
    v.exponent = Integer(p.max_exp_field);
    v.mantissa = Integer(1) << (p.frac_bits - 1); // canonical quiet NaN
    return v;
}

// Round the exact dyadic value sign*M*2^E (M > 0) into the format,
// round-to-nearest-even, handling subnormals, overflow to infinity, and
// underflow to signed zero. This is the single rounding kernel used by add/mul.
inline FpValue fp_round(int sign, const Integer& m, int e, FpFormat f) {
    const auto p = fp_detail::params(f);
    FpValue r;
    r.format = f;
    r.sign = Integer(sign ? 1 : 0);
    if (m.is_zero() || m.negative()) return r; // signed zero
    const std::size_t l = m.bit_length();
    const int top = static_cast<int>(l) - 1 + e; // floor(log2(|value|))
    const Integer two_f = Integer(1) << p.frac_bits;
    const Integer two_f1 = Integer(1) << (p.frac_bits + 1);
    int k;
    if (top - static_cast<int>(p.frac_bits) >= p.k_min)
        k = top - static_cast<int>(p.frac_bits);
    else
        k = p.k_min;
    const int shift = k - e;
    Integer s;
    if (shift <= 0) {
        s = m << static_cast<std::size_t>(-shift);
    } else {
        const Integer q = m >> static_cast<std::size_t>(shift);
        const Integer rem = m - (q << static_cast<std::size_t>(shift));
        const Integer half = Integer(1) << static_cast<std::size_t>(shift - 1);
        if (rem > half || (rem == half && q.test_bit(0))) s = q + 1;
        else s = q;
    }
    if (s == two_f1) { s = two_f; k += 1; } // significand carry
    if (s.is_zero()) return r; // underflow to signed zero
    const int exp_field = k + p.bias + static_cast<int>(p.frac_bits);
    if (exp_field >= p.max_exp_field) { // overflow -> infinity
        r.exponent = Integer(p.max_exp_field);
        return r;
    }
    if (k == p.k_min && s < two_f) { // subnormal
        r.mantissa = s;
        return r;
    }
    r.exponent = Integer(exp_field); // normal
    r.mantissa = s - two_f;
    return r;
}

namespace fp_detail {
// Decode a finite nonzero value into sign, positive significand M, exponent E
// with value = (-1)^sign * M * 2^E. Returns false for zero/inf/NaN.
inline bool decode_finite(const FpValue& v, int& sign, Integer& m, int& e) {
    const FpClass c = fp_classify(v);
    if (c != FpClass::normal && c != FpClass::subnormal) return false;
    const auto p = params(v.format);
    sign = v.sign == Integer(1) ? 1 : 0;
    if (c == FpClass::subnormal) {
        m = v.mantissa;
        e = p.k_min;
    } else {
        m = (Integer(1) << p.frac_bits) + v.mantissa;
        e = static_cast<int>(v.exponent.to_int64()) - p.bias - static_cast<int>(p.frac_bits);
    }
    return true;
}
} // namespace fp_detail

inline bool fp_add(const FpValue& a, const FpValue& b, FpValue& out) {
    if (a.format != b.format || !fp_value_valid(a) || !fp_value_valid(b)) return false;
    const FpFormat f = a.format;
    const FpClass ca = fp_classify(a), cb = fp_classify(b);
    const int sa = a.sign == Integer(1), sb = b.sign == Integer(1);
    if (ca == FpClass::nan || cb == FpClass::nan) { out = fp_nan(f); return true; }
    if (ca == FpClass::infinite && cb == FpClass::infinite) {
        if (sa != sb) { out = fp_nan(f); return true; }
        out = fp_infinity(sa, f); return true;
    }
    if (ca == FpClass::infinite) { out = fp_infinity(sa, f); return true; }
    if (cb == FpClass::infinite) { out = fp_infinity(sb, f); return true; }
    if (ca == FpClass::zero && cb == FpClass::zero) {
        out = fp_zero(sa == sb ? sa : false, f); return true;
    }
    if (ca == FpClass::zero) { out = b; return true; }
    if (cb == FpClass::zero) { out = a; return true; }
    int da, db, ea, eb; Integer ma, mb;
    fp_detail::decode_finite(a, da, ma, ea);
    fp_detail::decode_finite(b, db, mb, eb);
    const int e = ea < eb ? ea : eb;
    const Integer av = ma << static_cast<std::size_t>(ea - e);
    const Integer bv = mb << static_cast<std::size_t>(eb - e);
    const Integer c = (da ? -av : av) + (db ? -bv : bv);
    if (c.is_zero()) { out = fp_zero(false, f); return true; } // exact cancel -> +0
    const int sign = c.negative() ? 1 : 0;
    const Integer m = c.negative() ? -c : c;
    out = fp_round(sign, m, e, f);
    return true;
}

inline bool fp_mul(const FpValue& a, const FpValue& b, FpValue& out) {
    if (a.format != b.format || !fp_value_valid(a) || !fp_value_valid(b)) return false;
    const FpFormat f = a.format;
    const FpClass ca = fp_classify(a), cb = fp_classify(b);
    const int sa = a.sign == Integer(1), sb = b.sign == Integer(1);
    const int sign = sa ^ sb;
    if (ca == FpClass::nan || cb == FpClass::nan) { out = fp_nan(f); return true; }
    if (ca == FpClass::infinite || cb == FpClass::infinite) {
        if (ca == FpClass::zero || cb == FpClass::zero) { out = fp_nan(f); return true; }
        out = fp_infinity(sign, f); return true;
    }
    if (ca == FpClass::zero || cb == FpClass::zero) { out = fp_zero(sign, f); return true; }
    int da, db, ea, eb; Integer ma, mb;
    fp_detail::decode_finite(a, da, ma, ea);
    fp_detail::decode_finite(b, db, mb, eb);
    out = fp_round(sign, ma * mb, ea + eb, f);
    return true;
}

// Convert a value from its format to another (widen or narrow), using
// round-to-nearest-even for finite values via the shared fp_round kernel.
// Special values are carried over with canonical NaN/inf/zero of the target
// (NaN payloads are not propagated). Returns false for invalid input/target.
inline bool fp_convert(const FpValue& v, FpFormat to, FpValue& out) {
    if (!fp_value_valid(v) || !fp_detail::valid_format(to)) return false;
    const FpClass c = fp_classify(v);
    const int sign = v.sign == Integer(1) ? 1 : 0;
    switch (c) {
    case FpClass::nan:      out = fp_nan(to); return true;
    case FpClass::infinite: out = fp_infinity(sign, to); return true;
    case FpClass::zero:     out = fp_zero(sign, to); return true;
    default: break;
    }
    int s; Integer m; int e;
    if (!fp_detail::decode_finite(v, s, m, e)) return false;
    out = fp_round(s, m, e, to);
    return true;
}

inline FpCompare fp_compare(const FpValue& a, const FpValue& b) {
    const FpClass ca = fp_classify(a), cb = fp_classify(b);
    if (ca == FpClass::nan || cb == FpClass::nan) return FpCompare::unordered;
    const int sa = a.sign == Integer(1), sb = b.sign == Integer(1);
    const bool ai = ca == FpClass::infinite, bi = cb == FpClass::infinite;
    const bool az = ca == FpClass::zero, bz = cb == FpClass::zero;
    if (ai && bi) {
        if (sa == sb) return FpCompare::equal;
        return sa ? FpCompare::less : FpCompare::greater;
    }
    if (ai) return sa ? FpCompare::less : FpCompare::greater;
    if (bi) return sb ? FpCompare::greater : FpCompare::less;
    if (az && bz) return FpCompare::equal;          // +0 == -0
    if (az) return sb ? FpCompare::greater : FpCompare::less;
    if (bz) return sa ? FpCompare::less : FpCompare::greater;
    int da, db, ea, eb; Integer ma, mb;
    fp_detail::decode_finite(a, da, ma, ea);
    fp_detail::decode_finite(b, db, mb, eb);
    int cmp;
    if (da != db) cmp = da ? -1 : 1;
    else {
        const int mc = fp_detail::cmp_magnitude(ma, ea, mb, eb);
        cmp = da ? -mc : mc;
    }
    return cmp < 0 ? FpCompare::less : cmp > 0 ? FpCompare::greater : FpCompare::equal;
}

inline bool fp_eq(const FpValue& a, const FpValue& b) { return fp_compare(a, b) == FpCompare::equal; }
inline bool fp_lt(const FpValue& a, const FpValue& b) { return fp_compare(a, b) == FpCompare::less; }
inline bool fp_gt(const FpValue& a, const FpValue& b) { return fp_compare(a, b) == FpCompare::greater; }
inline bool fp_le(const FpValue& a, const FpValue& b) {
    const auto c = fp_compare(a, b); return c == FpCompare::less || c == FpCompare::equal;
}
inline bool fp_ge(const FpValue& a, const FpValue& b) {
    const auto c = fp_compare(a, b); return c == FpCompare::greater || c == FpCompare::equal;
}
inline bool fp_distinct(const FpValue& a, const FpValue& b) { return fp_compare(a, b) != FpCompare::equal; }

// A small deterministic set of representative bit patterns for one format.
inline std::vector<FpValue> fp_representative_domain(FpFormat f) {
    const auto p = fp_detail::params(f);
    std::vector<FpValue> v;
    v.push_back(fp_zero(false, f));
    v.push_back(fp_zero(true, f));
    v.push_back(fp_infinity(false, f));
    v.push_back(fp_infinity(true, f));
    v.push_back(fp_nan(f));
    v.push_back(fp_round(0, Integer(1), 0, f));   //  1
    v.push_back(fp_round(1, Integer(1), 0, f));   // -1
    v.push_back(fp_round(0, Integer(2), 0, f));   //  2
    v.push_back(fp_round(1, Integer(2), 0, f));   // -2
    v.push_back(fp_round(0, Integer(3), 0, f));   //  3
    v.push_back(fp_round(0, Integer(1), -1, f));  //  0.5
    v.push_back(fp_round(1, Integer(1), -1, f));  // -0.5
    { FpValue x; x.format = f; x.exponent = Integer(1); v.push_back(x); } // smallest normal
    { FpValue x; x.format = f; x.exponent = Integer(p.max_exp_field - 1);
      x.mantissa = (Integer(1) << p.frac_bits) - 1; v.push_back(x); }      // largest finite
    { FpValue x; x.format = f; x.mantissa = Integer(1); v.push_back(x); }  // smallest subnormal
    return v;
}

// ---------------------------------------------------------------------------
// Ground satisfiability fragment
// ---------------------------------------------------------------------------

enum class FpTermKind { variable, constant, add, mul, convert };
enum class FpPred { eq, le, lt, ge, gt, distinct };

struct FpTerm {
    FpTermKind kind = FpTermKind::constant;
    std::size_t variable = 0;     // index into FpProblem::variables (variable)
    FpValue constant{};           // constant
    std::size_t lhs = 0, rhs = 0; // child indices into FpProblem::terms (add/mul/convert: lhs only)
    FpFormat target_format = FpFormat::Float32; // result format (convert)
};

struct FpAssertion {
    FpPred pred = FpPred::eq;
    std::size_t lhs = 0, rhs = 0; // term indices
    bool negated = false;
};

struct FpProblem {
    std::vector<FpFormat> variables;
    std::vector<FpTerm> terms;
    std::vector<FpAssertion> assertions;
    std::vector<std::vector<FpValue>> domains; // parallel to variables; must be nonempty
};

struct FpModel { std::vector<FpValue> values; };
struct FpCertificate { std::vector<std::size_t> violated; }; // one per assignment
struct FpResult {
    FpStatus status = FpStatus::unknown;
    FpModel model;
    FpCertificate certificate;
};

namespace fp_detail {
inline bool spend(std::size_t& work) { if (!work) return false; --work; return true; }

inline bool pred_in_range(FpPred p) {
    switch (p) {
    case FpPred::eq: case FpPred::le: case FpPred::lt:
    case FpPred::ge: case FpPred::gt: case FpPred::distinct: return true;
    }
    return false;
}

// Structural + well-sortedness validation. Returns false -> caller reports
// `unknown` (unsupported / malformed), never sat/unsat.
inline bool valid(const FpProblem& p, std::size_t& work) {
    if (!spend(work)) return false;
    if (p.domains.size() != p.variables.size()) return false;
    for (std::size_t i = 0; i < p.variables.size(); ++i) {
        if (!spend(work) || p.domains[i].empty()) return false;
        for (const auto& v : p.domains[i])
            if (!spend(work) || !fp_value_valid(v) || v.format != p.variables[i]) return false;
    }
    std::vector<FpFormat> tf(p.terms.size(), FpFormat::Float32);
    for (std::size_t i = 0; i < p.terms.size(); ++i) {
        if (!spend(work)) return false;
        const FpTerm& t = p.terms[i];
        switch (t.kind) {
        case FpTermKind::variable:
            if (t.variable >= p.variables.size()) return false;
            tf[i] = p.variables[t.variable];
            break;
        case FpTermKind::constant:
            if (!fp_value_valid(t.constant)) return false;
            tf[i] = t.constant.format;
            break;
        case FpTermKind::add: case FpTermKind::mul:
            if (t.lhs >= i || t.rhs >= i) return false; // children precede parent
            if (tf[t.lhs] != tf[t.rhs]) return false;    // operand formats must match
            tf[i] = tf[t.lhs];
            break;
        case FpTermKind::convert:
            if (t.lhs >= i) return false;                 // child precedes parent
            if (!valid_format(t.target_format)) return false;
            tf[i] = t.target_format;
            break;
        default: return false;                           // unsupported op -> unknown
        }
    }
    for (const auto& a : p.assertions) {
        if (!spend(work) || !pred_in_range(a.pred)) return false;
        if (a.lhs >= p.terms.size() || a.rhs >= p.terms.size()) return false;
        if (tf[a.lhs] != tf[a.rhs]) return false;       // well-sorted comparison
    }
    return true;
}

// Evaluate the term DAG once per assignment, in index order (children first).
inline bool eval_terms(const FpProblem& p, const std::vector<FpValue>& model,
                       std::size_t& work, std::vector<FpValue>& tv) {
    tv.assign(p.terms.size(), FpValue{});
    for (std::size_t i = 0; i < p.terms.size(); ++i) {
        if (!spend(work)) return false;
        const FpTerm& t = p.terms[i];
        switch (t.kind) {
        case FpTermKind::variable:
            if (t.variable >= model.size() || !fp_value_valid(model[t.variable])) return false;
            tv[i] = model[t.variable];
            break;
        case FpTermKind::constant:
            if (!fp_value_valid(t.constant)) return false;
            tv[i] = t.constant;
            break;
        case FpTermKind::add: case FpTermKind::mul: {
            if (t.lhs >= i || t.rhs >= i) return false;
            FpValue out;
            const bool ok = t.kind == FpTermKind::add
                ? fp_add(tv[t.lhs], tv[t.rhs], out)
                : fp_mul(tv[t.lhs], tv[t.rhs], out);
            if (!ok) return false;
            tv[i] = out;
            break;
        }
        case FpTermKind::convert: {
            if (t.lhs >= i) return false;
            FpValue out;
            if (!fp_convert(tv[t.lhs], t.target_format, out)) return false;
            tv[i] = out;
            break;
        }
        default: return false;
        }
    }
    return true;
}

inline bool eval_pred(const FpAssertion& a, const std::vector<FpValue>& tv,
                      std::size_t& work, bool& result) {
    if (a.lhs >= tv.size() || a.rhs >= tv.size()) return false;
    const FpValue& l = tv[a.lhs];
    const FpValue& r = tv[a.rhs];
    if (l.format != r.format) return false;
    if (!spend(work)) return false;
    bool value;
    switch (a.pred) {
    case FpPred::eq:       value = fp_eq(l, r); break;
    case FpPred::le:       value = fp_le(l, r); break;
    case FpPred::lt:       value = fp_lt(l, r); break;
    case FpPred::ge:       value = fp_ge(l, r); break;
    case FpPred::gt:       value = fp_gt(l, r); break;
    case FpPred::distinct: value = fp_distinct(l, r); break;
    default: return false;
    }
    result = a.negated ? !value : value;
    return true;
}

// Evaluate all assertions under a model; report the first violated index.
inline bool eval_all(const FpProblem& p, const std::vector<FpValue>& model,
                     std::size_t& work, std::size_t& first_violated) {
    std::vector<FpValue> tv;
    if (!eval_terms(p, model, work, tv)) return false;
    first_violated = p.assertions.size();
    for (std::size_t i = 0; i < p.assertions.size(); ++i) {
        bool holds = false;
        if (!eval_pred(p.assertions[i], tv, work, holds)) return false;
        if (!holds) { first_violated = i; break; }
    }
    return true;
}

inline std::vector<std::size_t> first_index(const FpProblem& p) {
    return std::vector<std::size_t>(p.variables.size(), 0);
}
// 1 = advanced, 0 = current was the last assignment, -1 = budget exhausted.
inline int next_index(const FpProblem& p, std::vector<std::size_t>& idx, std::size_t& work) {
    for (std::size_t i = idx.size(); i > 0; --i) {
        if (!spend(work)) return -1;
        const std::size_t j = i - 1;
        if (idx[j] + 1 < p.domains[j].size()) { ++idx[j]; return 1; }
        idx[j] = 0;
    }
    return 0;
}
inline std::vector<FpValue> assignment(const FpProblem& p, const std::vector<std::size_t>& idx) {
    std::vector<FpValue> m;
    m.reserve(idx.size());
    for (std::size_t i = 0; i < idx.size(); ++i) m.push_back(p.domains[i][idx[i]]);
    return m;
}
} // namespace fp_detail

// Independent model checker: re-derives well-formedness, checks domain
// membership, and re-evaluates ALL assertions against the model.
inline bool check_fp_model(const FpProblem& p, const FpModel& m,
                           std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    if (!fp_detail::valid(p, work)) return false;
    if (m.values.size() != p.variables.size()) return false;
    for (std::size_t i = 0; i < m.values.size(); ++i) {
        if (!fp_detail::spend(work) || !fp_value_valid(m.values[i])) return false;
        if (m.values[i].format != p.variables[i]) return false;
        bool member = false;
        for (const auto& v : p.domains[i]) {
            if (!fp_detail::spend(work)) return false;
            if (fp_detail::same_bits(v, m.values[i])) { member = true; break; }
        }
        if (!member) return false;
    }
    std::size_t first_violated = 0;
    if (!fp_detail::eval_all(p, m.values, work, first_violated)) return false;
    return first_violated == p.assertions.size();
}

// Independent certificate checker: reconstruct every assignment from the
// problem, require the cited assertion to be violated, and require exact count.
inline bool check_fp_certificate(const FpProblem& p, const FpCertificate& cert,
                                 std::size_t max_work = 1000000) {
    std::size_t work = max_work;
    if (!fp_detail::valid(p, work)) return false;
    auto idx = fp_detail::first_index(p);
    std::size_t pos = 0;
    for (;;) {
        if (!fp_detail::spend(work)) return false;
        if (pos == cert.violated.size()) return false; // missing entry
        const std::size_t vi = cert.violated[pos++];
        if (vi >= p.assertions.size()) return false;
        const auto model = fp_detail::assignment(p, idx);
        std::vector<FpValue> tv;
        if (!fp_detail::eval_terms(p, model, work, tv)) return false;
        bool holds = false;
        if (!fp_detail::eval_pred(p.assertions[vi], tv, work, holds)) return false;
        if (holds) return false; // cited assertion is not violated
        const int adv = fp_detail::next_index(p, idx, work);
        if (adv < 0) return false;
        if (adv == 0) return pos == cert.violated.size(); // no extra entries
    }
}

// Bounded ground satisfiability. An explicit work budget bounds the whole
// enumeration; exhaustion yields `unknown`, never `unsat`.
inline FpResult solve_fp(const FpProblem& p, std::size_t max_work = 1000000) {
    FpResult result; // default: unknown
    std::size_t work = max_work;
    if (!fp_detail::valid(p, work)) return result;
    auto idx = fp_detail::first_index(p);
    for (;;) {
        const auto model = fp_detail::assignment(p, idx);
        std::size_t first_violated = 0;
        if (!fp_detail::eval_all(p, model, work, first_violated)) return FpResult{};
        if (first_violated == p.assertions.size()) {
            FpModel m; m.values = model;
            if (!check_fp_model(p, m, max_work)) return FpResult{};
            result.status = FpStatus::sat;
            result.model = std::move(m);
            return result;
        }
        result.certificate.violated.push_back(first_violated);
        const int adv = fp_detail::next_index(p, idx, work);
        if (adv < 0) return FpResult{};
        if (adv == 0) {
            if (!check_fp_certificate(p, result.certificate, max_work)) return FpResult{};
            result.status = FpStatus::unsat;
            return result;
        }
    }
}

} // namespace smtlib2::fp
