#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/fp.hpp>
#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

using namespace smtlib2;
using namespace smtlib2::fp;

// Build a Float32/Float64 value directly from a hex interchange bit pattern.
static FpValue mk(FpFormat f, const char* hex) {
    return fp_from_bits(Integer(std::string_view(hex), 16), f);
}
static FpValue r32(int sign, std::int64_t m, int e) {
    return fp_round(sign, Integer(m), e, FpFormat::Float32);
}

static FpTerm var(std::size_t i) {
    FpTerm t; t.kind = FpTermKind::variable; t.variable = i; return t;
}
static FpTerm con(const FpValue& v) {
    FpTerm t; t.kind = FpTermKind::constant; t.constant = v; return t;
}
static FpTerm bin(FpTermKind k, std::size_t a, std::size_t b) {
    FpTerm t; t.kind = k; t.lhs = a; t.rhs = b; return t;
}
static FpTerm cvt(std::size_t child, FpFormat target) {
    FpTerm t; t.kind = FpTermKind::convert; t.lhs = child; t.target_format = target; return t;
}
static FpAssertion asr(FpPred p, std::size_t a, std::size_t b, bool neg = false) {
    FpAssertion x; x.pred = p; x.lhs = a; x.rhs = b; x.negated = neg; return x;
}

int main() {
    // ---- Exact bit-pattern decode/encode and known IEEE values -----------
    const FpValue one32 = mk(FpFormat::Float32, "3f800000");
    assert(fp_classify(one32) == FpClass::normal);
    assert(one32.sign == 0 && one32.exponent == 127 && one32.mantissa == 0);
    assert(fp_to_bits(one32) == Integer("3f800000", 16));

    const FpValue negtwo32 = mk(FpFormat::Float32, "c0000000");
    assert(negtwo32.sign == 1 && negtwo32.exponent == 128 && negtwo32.mantissa == 0);
    assert(fp_to_bits(negtwo32) == Integer("c0000000", 16));

    // Round-trip a spread of patterns in both formats.
    for (auto hex : {"00000000", "80000000", "7f800000", "ff800000",
                     "7fc00000", "00000001", "007fffff", "7f7fffff",
                     "40400000", "3f000000", "c0400000"})
        assert(fp_to_bits(fp_from_bits(Integer(hex, 16), FpFormat::Float32)) == Integer(hex, 16));
    for (auto hex : {"0000000000000000", "8000000000000000",
                     "7ff0000000000000", "fff0000000000000",
                     "7ff8000000000000", "0000000000000001",
                     "3ff0000000000000", "4000000000000000",
                     "c000000000000000", "7fefffffffffffff"})
        assert(fp_to_bits(fp_from_bits(Integer(hex, 16), FpFormat::Float64)) == Integer(hex, 16));

    // Out-of-range / negative patterns are errors (not silently truncated).
    {
        bool threw = false;
        try { (void)fp_from_bits(Integer("100000000", 16), FpFormat::Float32); }
        catch (const std::domain_error&) { threw = true; }
        assert(threw);
        threw = false;
        try { (void)fp_from_bits(Integer(-1), FpFormat::Float32); }
        catch (const std::domain_error&) { threw = true; }
        assert(threw);
    }

    // Classification of special values.
    assert(fp_classify(fp_zero(false, FpFormat::Float32)) == FpClass::zero);
    assert(fp_classify(fp_zero(true, FpFormat::Float64)) == FpClass::zero);
    assert(fp_classify(fp_infinity(false, FpFormat::Float32)) == FpClass::infinite);
    assert(fp_classify(fp_infinity(true, FpFormat::Float64)) == FpClass::infinite);
    assert(fp_classify(fp_nan(FpFormat::Float32)) == FpClass::nan);
    assert(fp_classify(mk(FpFormat::Float32, "00000001")) == FpClass::subnormal);
    assert(fp_classify(mk(FpFormat::Float32, "00800000")) == FpClass::normal);

    // fp_value_valid rejects out-of-range fields.
    {
        FpValue bad = one32; bad.mantissa = Integer(1) << 23; // 2^23
        assert(!fp_value_valid(bad));
        bad = one32; bad.exponent = Integer(256);
        assert(!fp_value_valid(bad));
        bad = one32; bad.sign = Integer(2);
        assert(!fp_value_valid(bad));
        assert(fp_value_valid(one32));
    }

    // ---- Exact conversion to Rational (no host float) --------------------
    {
        Rational r;
        assert(fp_to_rational(one32, r) && r == Rational(1));
        assert(fp_to_rational(mk(FpFormat::Float32, "3f000000"), r) && r == Rational(1, 2));
        assert(fp_to_rational(mk(FpFormat::Float32, "40400000"), r) && r == Rational(3));
        assert(fp_to_rational(mk(FpFormat::Float32, "c0000000"), r) && r == Rational(-2));
        assert(fp_to_rational(fp_zero(true, FpFormat::Float32), r) && r == Rational(0));
        // smallest subnormal 2^-149 -> exact 1 / 2^149
        assert(fp_to_rational(mk(FpFormat::Float32, "00000001"), r) &&
               r == Rational(1, Integer(1) << 149));
        // inf / NaN have no rational value
        assert(!fp_to_rational(fp_infinity(false, FpFormat::Float32), r));
        assert(!fp_to_rational(fp_nan(FpFormat::Float32), r));
        // Float64 1.0 and 2.0
        assert(fp_to_rational(mk(FpFormat::Float64, "3ff0000000000000"), r) && r == Rational(1));
        assert(fp_to_rational(mk(FpFormat::Float64, "4000000000000000"), r) && r == Rational(2));
    }

    // ---- fp_round builds exact small values with correct bits -------------
    assert(fp_to_bits(r32(0, 1, 0)) == Integer("3f800000", 16));   //  1.0
    assert(fp_to_bits(r32(0, 2, 0)) == Integer("40000000", 16));   //  2.0
    assert(fp_to_bits(r32(0, 3, 0)) == Integer("40400000", 16));   //  3.0
    assert(fp_to_bits(r32(1, 3, 0)) == Integer("c0400000", 16));   // -3.0
    assert(fp_to_bits(r32(0, 1, -1)) == Integer("3f000000", 16));  //  0.5
    assert(fp_to_bits(r32(0, 6, 0)) == Integer("40c00000", 16));   //  6.0

    // ---- fp_add: known exact results and special values ------------------
    {
        const FpValue one = mk(FpFormat::Float32, "3f800000");
        const FpValue two = mk(FpFormat::Float32, "40000000");
        const FpValue three = mk(FpFormat::Float32, "40400000");
        const FpValue six = mk(FpFormat::Float32, "40c00000");
        FpValue out;
        assert(fp_add(one, two, out) && fp_eq(out, three));
        assert(fp_add(one, one, out) && fp_eq(out, two));
        assert(fp_add(mk(FpFormat::Float32, "3f000000"),
                      mk(FpFormat::Float32, "3f000000"), out) && fp_eq(out, one)); // .5+.5
        // exact cancellation produces +0
        assert(fp_add(three, mk(FpFormat::Float32, "c0400000"), out));
        assert(fp_classify(out) == FpClass::zero && out.sign == 0);
        // -0 + -0 = -0 ; +0 + -0 = +0
        assert(fp_add(fp_zero(true, FpFormat::Float32), fp_zero(true, FpFormat::Float32), out) &&
               fp_classify(out) == FpClass::zero && out.sign == 1);
        assert(fp_add(fp_zero(false, FpFormat::Float32), fp_zero(true, FpFormat::Float32), out) &&
               fp_classify(out) == FpClass::zero && out.sign == 0);
        // x + 0 = x (returns the exact other operand)
        assert(fp_add(three, fp_zero(false, FpFormat::Float32), out) &&
               fp_to_bits(out) == fp_to_bits(three));
        // infinities
        assert(fp_add(fp_infinity(false, FpFormat::Float32), one, out) &&
               fp_classify(out) == FpClass::infinite && out.sign == 0);
        assert(fp_add(fp_infinity(false, FpFormat::Float32),
                      fp_infinity(true, FpFormat::Float32), out) &&
               fp_classify(out) == FpClass::nan);
        // NaN propagates
        assert(fp_add(fp_nan(FpFormat::Float32), one, out) && fp_classify(out) == FpClass::nan);
        // overflow: largest finite + largest finite -> +inf
        assert(fp_add(mk(FpFormat::Float32, "7f7fffff"),
                      mk(FpFormat::Float32, "7f7fffff"), out) &&
               fp_classify(out) == FpClass::infinite && out.sign == 0);
        // format mismatch is unsupported
        assert(!fp_add(one, mk(FpFormat::Float64, "3ff0000000000000"), out));
    }

    // ---- fp_mul: known exact results and special values ------------------
    {
        const FpValue two = mk(FpFormat::Float32, "40000000");
        const FpValue three = mk(FpFormat::Float32, "40400000");
        const FpValue six = mk(FpFormat::Float32, "40c00000");
        FpValue out;
        assert(fp_mul(two, three, out) && fp_eq(out, six));
        assert(fp_mul(mk(FpFormat::Float32, "c0000000"), three, out) &&
               fp_eq(out, mk(FpFormat::Float32, "c0c00000"))); // -6
        assert(fp_mul(fp_infinity(false, FpFormat::Float32), two, out) &&
               fp_classify(out) == FpClass::infinite && out.sign == 0);
        assert(fp_mul(fp_infinity(true, FpFormat::Float32), two, out) &&
               fp_classify(out) == FpClass::infinite && out.sign == 1);
        assert(fp_mul(fp_infinity(false, FpFormat::Float32),
                      fp_zero(false, FpFormat::Float32), out) && fp_classify(out) == FpClass::nan);
        assert(fp_mul(fp_zero(true, FpFormat::Float32), three, out) &&
               fp_classify(out) == FpClass::zero && out.sign == 1); // -0
        assert(fp_mul(fp_nan(FpFormat::Float32), two, out) && fp_classify(out) == FpClass::nan);
        // underflow: (smallest subnormal)^2 -> signed zero
        assert(fp_mul(mk(FpFormat::Float32, "00000001"),
                      mk(FpFormat::Float32, "00000001"), out) &&
               fp_classify(out) == FpClass::zero && out.sign == 0);
        assert(!fp_mul(two, mk(FpFormat::Float64, "4000000000000000"), out));
    }

    // ---- fp_compare and derived predicates -------------------------------
    {
        const FpValue one = mk(FpFormat::Float32, "3f800000");
        const FpValue two = mk(FpFormat::Float32, "40000000");
        const FpValue neg1 = mk(FpFormat::Float32, "bf800000");
        const FpValue nan = fp_nan(FpFormat::Float32);
        assert(fp_compare(one, two) == FpCompare::less);
        assert(fp_compare(two, one) == FpCompare::greater);
        assert(fp_compare(one, mk(FpFormat::Float32, "3f800000")) == FpCompare::equal);
        assert(fp_compare(neg1, one) == FpCompare::less);
        assert(fp_compare(fp_zero(false, FpFormat::Float32),
                          fp_zero(true, FpFormat::Float32)) == FpCompare::equal); // +0 == -0
        assert(fp_compare(nan, nan) == FpCompare::unordered);
        assert(fp_compare(nan, one) == FpCompare::unordered);
        // infinities bracket all finites
        assert(fp_compare(fp_infinity(false, FpFormat::Float32), two) == FpCompare::greater);
        assert(fp_compare(fp_infinity(true, FpFormat::Float32), neg1) == FpCompare::less);
        assert(fp_compare(fp_infinity(false, FpFormat::Float32),
                          fp_infinity(true, FpFormat::Float32)) == FpCompare::greater);
        assert(fp_compare(fp_infinity(false, FpFormat::Float32),
                          fp_infinity(false, FpFormat::Float32)) == FpCompare::equal);
        // derived predicates incl. NaN behavior
        assert(fp_eq(one, one) && !fp_eq(one, two));
        assert(fp_lt(one, two) && fp_le(one, one) && fp_gt(two, one) && fp_ge(two, two));
        assert(!fp_lt(nan, one) && !fp_le(nan, one) && !fp_gt(one, nan) && !fp_eq(nan, nan));
        assert(fp_distinct(one, two) && fp_distinct(nan, nan)); // unordered -> distinct
    }

    // ---- representative domain is bounded, valid, same-format -----------
    {
        auto d = fp_representative_domain(FpFormat::Float32);
        assert(!d.empty() && d.size() < 64);
        for (const auto& v : d) assert(fp_value_valid(v) && v.format == FpFormat::Float32);
    }

    // ---- Ground SAT ------------------------------------------------------
    // x + y == 3  AND  x != y   (over the representative Float32 domain)
    FpProblem sat;
    sat.variables = {FpFormat::Float32, FpFormat::Float32};
    sat.terms = {var(0), var(1), con(mk(FpFormat::Float32, "40400000")),
                 bin(FpTermKind::add, 0, 1)};
    sat.assertions = {asr(FpPred::eq, 3, 2), asr(FpPred::distinct, 0, 1)};
    sat.domains = {fp_representative_domain(FpFormat::Float32),
                   fp_representative_domain(FpFormat::Float32)};
    {
        FpResult r = solve_fp(sat);
        assert(r.status == FpStatus::sat);
        assert(check_fp_model(sat, r.model));           // independent model check
        assert(r.model.values.size() == 2);
        assert(!check_fp_certificate(sat, r.certificate)); // no cert for sat
        // Re-evaluate the two assertions under the produced model by hand.
        const FpValue& x = r.model.values[0];
        const FpValue& y = r.model.values[1];
        FpValue sum;
        assert(fp_add(x, y, sum));
        assert(fp_eq(sum, mk(FpFormat::Float32, "40400000"))); // x + y == 3
        assert(fp_distinct(x, y));                              // x != y
    }

    // ---- Model rejection -------------------------------------------------
    {
        FpResult r = solve_fp(sat);
        assert(r.status == FpStatus::sat);
        FpModel good = r.model;
        assert(check_fp_model(sat, good));
        assert(!check_fp_model(sat, good, 0)); // budget -> false
        // wrong arity
        FpModel short_model; short_model.values = {good.values[0]};
        assert(!check_fp_model(sat, short_model));
        // value outside the declared domain
        FpModel off = good; off.values[0] = mk(FpFormat::Float32, "41400000"); // 12.0
        assert(!check_fp_model(sat, off));
        // in-domain but violates the assertions (+0, +0 gives 0 != 3)
        FpModel wrong = good;
        wrong.values[0] = fp_zero(false, FpFormat::Float32);
        wrong.values[1] = fp_zero(false, FpFormat::Float32);
        assert(!check_fp_model(sat, wrong));
    }

    // ---- Ground UNSAT + certificate --------------------------------------
    // A constant-false comparison 1.0 == 2.0 is violated by every assignment.
    auto build_unsat = []() {
        FpProblem p;
        p.variables = {FpFormat::Float32};
        p.terms = {var(0), con(mk(FpFormat::Float32, "3f800000")),
                   con(mk(FpFormat::Float32, "40000000"))};
        p.assertions = {asr(FpPred::eq, 1, 2)};
        p.domains = {fp_representative_domain(FpFormat::Float32)};
        return p;
    };
    FpProblem unsat = build_unsat();
    {
        FpResult r = solve_fp(unsat);
        assert(r.status == FpStatus::unsat);
        assert(r.certificate.violated.size() == unsat.domains[0].size());
        assert(check_fp_certificate(unsat, r.certificate)); // independent check
        assert(!check_fp_model(unsat, r.model));
        assert(!check_fp_certificate(unsat, r.certificate, 0)); // budget
        // certificate tampering is rejected
        FpCertificate c = r.certificate;
        c.violated.pop_back();                       // missing entry
        assert(!check_fp_certificate(unsat, c));
        c = r.certificate; c.violated.push_back(0);  // extra entry
        assert(!check_fp_certificate(unsat, c));
        c = r.certificate; c.violated[0] = unsat.assertions.size(); // out of range
        assert(!check_fp_certificate(unsat, c));
    }

    // ---- Certificate that cites a satisfied assertion is rejected --------
    // a0: x == x (true for non-NaN, false for NaN); a1: 1 == 2 (always false).
    {
        FpProblem p;
        p.variables = {FpFormat::Float32};
        p.terms = {var(0), con(mk(FpFormat::Float32, "3f800000")),
                   con(mk(FpFormat::Float32, "40000000"))};
        p.assertions = {asr(FpPred::eq, 0, 0), asr(FpPred::eq, 1, 2)};
        p.domains = {fp_representative_domain(FpFormat::Float32)};
        FpResult r = solve_fp(p);
        assert(r.status == FpStatus::unsat);
        assert(check_fp_certificate(p, r.certificate));
        // First assignment is +0, where a0 holds and a1 fails -> cert[0] == 1.
        assert(r.certificate.violated[0] == 1);
        FpCertificate c = r.certificate;
        c.violated[0] = 0; // cites a0, which is NOT violated for +0
        assert(!check_fp_certificate(p, c));
    }

    // ---- Negated literals are honored ------------------------------------
    {
        FpProblem p = build_unsat();
        p.assertions = {asr(FpPred::eq, 1, 2, true)}; // NOT(1 == 2) -> true
        FpResult r = solve_fp(p);
        assert(r.status == FpStatus::sat);
        assert(check_fp_model(p, r.model));
    }

    // ---- Zero-variable ground problems -----------------------------------
    {
        FpProblem sat0;
        sat0.terms = {con(mk(FpFormat::Float32, "3f800000")),
                      con(mk(FpFormat::Float32, "3f800000"))};
        sat0.assertions = {asr(FpPred::eq, 0, 1)};
        sat0.domains = {}; // zero variables -> zero domains
        FpResult r = solve_fp(sat0);
        assert(r.status == FpStatus::sat && r.model.values.empty());
        assert(check_fp_model(sat0, r.model));

        FpProblem unsat0 = sat0;
        unsat0.terms[1] = con(mk(FpFormat::Float32, "40000000")); // 1 != 1 -> 1 != 2
        FpResult u = solve_fp(unsat0);
        assert(u.status == FpStatus::unsat);
        assert(u.certificate.violated.size() == 1); // exactly one (empty) assignment
        assert(check_fp_certificate(unsat0, u.certificate));
    }

    // ---- Unknown: budget exhaustion (never masquerades as unsat) --------
    {
        assert(solve_fp(unsat, 0).status == FpStatus::unknown);
        assert(solve_fp(unsat, 1).status == FpStatus::unknown);
        assert(solve_fp(unsat, 5).status == FpStatus::unknown);
        // A larger domain with a mid-sized budget: validation passes but the
        // enumeration cannot finish -> unknown, with an empty certificate.
        FpProblem big = build_unsat();
        big.domains = {std::vector<FpValue>(30, fp_zero(false, FpFormat::Float32))};
        FpResult r = solve_fp(big, 60);
        assert(r.status == FpStatus::unknown);
        assert(r.certificate.violated.empty());
        assert(solve_fp(big).status == FpStatus::unsat);
        assert(check_fp_certificate(big, solve_fp(big).certificate));
    }

    // ---- Unknown: unsupported ops / ill-sorted / malformed --------------
    {
        // unrecognized term kind
        FpProblem bad = build_unsat();
        bad.terms.push_back(bin(static_cast<FpTermKind>(99), 1, 2));
        assert(solve_fp(bad).status == FpStatus::unknown);
        // unrecognized predicate
        bad = build_unsat();
        bad.assertions = {asr(static_cast<FpPred>(99), 1, 2)};
        assert(solve_fp(bad).status == FpStatus::unknown);
        // format-mismatched add operands
        bad = build_unsat();
        bad.terms = {con(mk(FpFormat::Float32, "3f800000")),
                     con(mk(FpFormat::Float64, "3ff0000000000000")),
                     bin(FpTermKind::add, 0, 1)};
        bad.assertions = {asr(FpPred::eq, 2, 2)};
        assert(solve_fp(bad).status == FpStatus::unknown);
        // comparison across formats
        bad = build_unsat();
        bad.terms = {con(mk(FpFormat::Float32, "3f800000")),
                     con(mk(FpFormat::Float64, "3ff0000000000000"))};
        bad.assertions = {asr(FpPred::eq, 0, 1)};
        assert(solve_fp(bad).status == FpStatus::unknown);
        // empty domain
        bad = build_unsat();
        bad.domains = {{}};
        assert(solve_fp(bad).status == FpStatus::unknown);
        // mismatched domain count
        bad = build_unsat();
        bad.domains = {};
        assert(solve_fp(bad).status == FpStatus::unknown);
        // ill-formed term indices (children after parent / out of range)
        bad = build_unsat();
        bad.assertions = {asr(FpPred::eq, 0, 99)};
        assert(solve_fp(bad).status == FpStatus::unknown);
    }

    // ---- Float64 end-to-end value ops ------------------------------------
    {
        const FpValue one = mk(FpFormat::Float64, "3ff0000000000000");
        const FpValue two = mk(FpFormat::Float64, "4000000000000000");
        const FpValue three = mk(FpFormat::Float64, "4008000000000000");
        FpValue out;
        assert(fp_add(one, two, out) && fp_eq(out, three));
        assert(fp_mul(two, two, out) && fp_eq(out, mk(FpFormat::Float64, "4010000000000000")));
        assert(fp_compare(one, two) == FpCompare::less);
    }

    // ---- binary16 exact value layer (no host float) ----------------------
    {
        const FpValue one16 = mk(FpFormat::Float16, "3c00");
        assert(fp_classify(one16) == FpClass::normal);
        assert(one16.sign == 0 && one16.exponent == 15 && one16.mantissa == 0);
        assert(fp_to_bits(one16) == Integer("3c00", 16));
        for (auto hex : {"0000", "8000", "7c00", "fc00", "7e00",
                         "0001", "03ff", "0400", "7bff", "4000", "3800", "c000"})
            assert(fp_to_bits(fp_from_bits(Integer(hex, 16), FpFormat::Float16)) ==
                   Integer(hex, 16));
        assert(fp_classify(fp_nan(FpFormat::Float16)) == FpClass::nan);
        assert(fp_classify(fp_infinity(false, FpFormat::Float16)) == FpClass::infinite);
        assert(fp_classify(mk(FpFormat::Float16, "0001")) == FpClass::subnormal);
        assert(fp_classify(mk(FpFormat::Float16, "0400")) == FpClass::normal);
        Rational r;
        assert(fp_to_rational(mk(FpFormat::Float16, "0001"), r) &&
               r == Rational(1, Integer(1) << 24)); // smallest subnormal = 2^-24
        bool threw = false;
        try { (void)fp_from_bits(Integer("10000", 16), FpFormat::Float16); }
        catch (const std::domain_error&) { threw = true; }
        assert(threw); // 17-bit pattern out of range for binary16
        assert(fp_to_bits(fp_round(0, Integer(1), 0, FpFormat::Float16)) == Integer("3c00", 16));
        assert(fp_to_bits(fp_round(0, Integer(2), 0, FpFormat::Float16)) == Integer("4000", 16));
        assert(fp_to_bits(fp_round(1, Integer(3), 0, FpFormat::Float16)) == Integer("c200", 16));
        FpValue out;
        assert(fp_add(one16, one16, out) && fp_to_rational(out, r) && r == Rational(2));
        assert(fp_mul(mk(FpFormat::Float16, "4000"), mk(FpFormat::Float16, "4200"), out) &&
               fp_to_rational(out, r) && r == Rational(6)); // 2 * 3 = 6
        assert(fp_compare(fp_infinity(false, FpFormat::Float16), one16) == FpCompare::greater);
        assert(fp_compare(fp_nan(FpFormat::Float16), one16) == FpCompare::unordered);
        auto d16 = fp_representative_domain(FpFormat::Float16);
        assert(!d16.empty() && d16.size() < 64);
        for (const auto& v : d16) assert(fp_value_valid(v) && v.format == FpFormat::Float16);
    }

    // ---- round-to-nearest-even -------------------------------------------
    {
        // binary16 has 10 fraction bits; ULP at 1.0 is 2^-10.
        // tie exactly at 1 + 2^-11 -> round to even (down) -> 1.0 = 0x3c00
        assert(fp_to_bits(fp_round(0, Integer(2049), -11, FpFormat::Float16)) == Integer("3c00", 16));
        // tie at 1 + 3*2^-11 -> round to even (up) -> 1 + 2*2^-10 = 0x3c02
        assert(fp_to_bits(fp_round(0, Integer(2051), -11, FpFormat::Float16)) == Integer("3c02", 16));
        // just above the first midpoint -> round up -> 1 + 2^-10 = 0x3c01
        assert(fp_to_bits(fp_round(0, Integer(4099), -12, FpFormat::Float16)) == Integer("3c01", 16));
        FpValue out;
        // rounding inside fp.add: 1.0 + smallest subnormal (2^-24) rounds back to 1.0
        assert(fp_add(mk(FpFormat::Float16, "3c00"), mk(FpFormat::Float16, "0001"), out) &&
               fp_eq(out, mk(FpFormat::Float16, "3c00")));
        // overflow inside fp.mul: max finite * 2 -> +inf
        assert(fp_mul(mk(FpFormat::Float16, "7bff"), mk(FpFormat::Float16, "4000"), out) &&
               fp_classify(out) == FpClass::infinite && out.sign == 0);
    }

    // ---- conversions: FP format -> FP format, bit pattern <-> BitVector ---
    {
        const FpValue one32  = mk(FpFormat::Float32, "3f800000");
        const FpValue one64  = mk(FpFormat::Float64, "3ff0000000000000");
        const FpValue one16  = mk(FpFormat::Float16, "3c00");
        const FpValue three32 = mk(FpFormat::Float32, "40400000");
        const FpValue three16 = mk(FpFormat::Float16, "4200");
        FpValue out;
        assert(fp_convert(one32, FpFormat::Float64, out) && fp_eq(out, one64));  // widen exact
        assert(fp_convert(one16, FpFormat::Float32, out) && fp_eq(out, one32));  // widen exact
        assert(fp_convert(three32, FpFormat::Float16, out) && fp_eq(out, three16)); // narrow exact
        assert(fp_convert(one32, FpFormat::Float32, out) &&
               fp_to_bits(out) == fp_to_bits(one32));                           // identity
        assert(fp_convert(fp_nan(FpFormat::Float32), FpFormat::Float16, out) &&
               fp_classify(out) == FpClass::nan && out.format == FpFormat::Float16);
        assert(fp_convert(fp_infinity(true, FpFormat::Float64), FpFormat::Float32, out) &&
               fp_classify(out) == FpClass::infinite && out.sign == 1);
        assert(fp_convert(fp_zero(true, FpFormat::Float32), FpFormat::Float64, out) &&
               fp_classify(out) == FpClass::zero && out.sign == 1);
        // narrowing a binary32 value 1 + 2^-20 rounds (nearest-even) back to 1.0
        const FpValue near = fp_round(0, Integer(1048577), -20, FpFormat::Float32);
        assert(fp_convert(near, FpFormat::Float16, out) && fp_eq(out, one16));
        // narrowing overflow: binary64 2^100 -> binary16 +inf
        const FpValue huge = fp_round(0, Integer(1), 100, FpFormat::Float64);
        assert(fp_convert(huge, FpFormat::Float16, out) && fp_classify(out) == FpClass::infinite);
        // invalid target format is unsupported -> false
        assert(!fp_convert(one32, static_cast<FpFormat>(99), out));
        // exact fixed-width BitVector interchange helpers
        assert(fp_to_bitvector(one32).width() == 32);
        assert(fp_to_bitvector(one16).width() == 16);
        assert(fp_to_bitvector(one64).width() == 64);
        assert(fp_to_bits(fp_from_bitvector(fp_to_bitvector(mk(FpFormat::Float16, "7bff")),
                                            FpFormat::Float16)) == Integer("7bff", 16));
        bool threw = false;
        try { (void)fp_from_bitvector(fp_to_bitvector(one32), FpFormat::Float16); }
        catch (const std::domain_error&) { threw = true; }
        assert(threw); // width mismatch is an error, not silently truncated
    }

    // ---- ground SAT / UNSAT exercising a conversion term -----------------
    {
        FpProblem sat;
        sat.variables = {FpFormat::Float16};
        sat.terms = {var(0), cvt(0, FpFormat::Float32),
                     con(mk(FpFormat::Float32, "3f800000"))};
        sat.assertions = {asr(FpPred::eq, 1, 2)}; // convert(x) == 1.0f32
        sat.domains = {fp_representative_domain(FpFormat::Float16)};
        FpResult r = solve_fp(sat);
        assert(r.status == FpStatus::sat);
        assert(check_fp_model(sat, r.model)); // independent model check
        FpValue conv;
        assert(fp_convert(r.model.values[0], FpFormat::Float32, conv));
        assert(fp_eq(conv, mk(FpFormat::Float32, "3f800000")));

        FpProblem unsat;
        unsat.variables = {FpFormat::Float16};
        unsat.terms = {var(0), cvt(0, FpFormat::Float32),
                       con(mk(FpFormat::Float32, "3f800000")),
                       con(mk(FpFormat::Float32, "40000000"))};
        unsat.assertions = {asr(FpPred::eq, 2, 3)}; // 1.0 == 2.0 always false
        unsat.domains = {fp_representative_domain(FpFormat::Float16)};
        FpResult u = solve_fp(unsat);
        assert(u.status == FpStatus::unsat);
        assert(u.certificate.violated.size() == unsat.domains[0].size());
        assert(check_fp_certificate(unsat, u.certificate)); // independent cert check

        // ill-formed convert term (child not preceding parent) -> unknown
        FpProblem bad = sat;
        bad.terms = {cvt(1, FpFormat::Float32), con(mk(FpFormat::Float32, "3f800000"))};
        bad.assertions = {asr(FpPred::eq, 0, 1)};
        assert(solve_fp(bad).status == FpStatus::unknown);
        // invalid conversion target format -> unknown
        bad = sat;
        bad.terms[1] = cvt(0, static_cast<FpFormat>(99));
        assert(solve_fp(bad).status == FpStatus::unknown);
    }

    return 0;
}
