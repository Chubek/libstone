#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/bitvector.hpp>
#include <smtlib2/bv_solver.hpp>
#include <cassert>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using smtlib2::BitVector;
using smtlib2::Integer;
namespace bv_solver = smtlib2::bv_solver;

template<class Exception, class Function>
void expect_throw(Function f) {
    bool caught = false;
    try { f(); } catch (const Exception&) { caught = true; }
    assert(caught);
}

int order(int a, int b) { return (a > b) - (a < b); }

void exhaustive_small_widths() {
    for (unsigned width = 1; width <= 6; ++width) {
        const int modulus = 1 << width;
        const int mask = modulus - 1;
        const auto signed_of = [&](int n) { return n < modulus / 2 ? n : n - modulus; };
        const auto expect = [&](const BitVector& result, int value) {
            assert(result.width() == width);
            assert(result.unsigned_value() == ((value % modulus + modulus) % modulus));
        };
        for (int a = 0; a < modulus; ++a) {
            const BitVector av(width, a);
            const int sa = signed_of(a);
            assert(av.signed_value() == sa);
            expect(BitVector(width, a - 2 * modulus), a);
            expect(BitVector(width, a + 2 * modulus), a);
            expect(-av, -a);
            expect(~av, mask ^ a);
            for (int b = 0; b < modulus; ++b) {
                const BitVector bv(width, b);
                const int sb = signed_of(b);
                assert((av == bv) == (a == b));
                assert(av.unsigned_compare(bv) == order(a, b));
                assert(av.signed_compare(bv) == order(sa, sb));
                expect(av + bv, a + b);
                expect(av - bv, a - b);
                expect(av * bv, a * b);
                expect(av & bv, a & b);
                expect(av | bv, a | b);
                expect(av ^ bv, a ^ b);
                expect(av.udiv(bv), b ? a / b : mask);
                expect(av.urem(bv), b ? a % b : a);
                expect(av.sdiv(bv), sb ? sa / sb : sa < 0 ? 1 : -1);
                const int signed_rem = sb ? sa % sb : sa;
                expect(av.srem(bv), signed_rem);
                expect(av.smod(bv), sb && signed_rem && (signed_rem < 0) != (sb < 0)
                                        ? signed_rem + sb : signed_rem);
                if (b >= static_cast<int>(width)) {
                    expect(av.shl(bv), 0);
                    expect(av.lshr(bv), 0);
                    expect(av.ashr(bv), sa < 0 ? -1 : 0);
                } else {
                    expect(av.shl(bv), a << b);
                    expect(av.lshr(bv), a >> b);
                    const int scale = 1 << b;
                    expect(av.ashr(bv), sa < 0 ? (sa - (scale - 1)) / scale : sa / scale);
                }
            }
            for (unsigned high = 0; high < width; ++high) {
                for (unsigned low = 0; low <= high; ++low) {
                    const auto result = av.extract(high, low);
                    assert(result.width() == high - low + 1);
                    assert(result.unsigned_value() == ((a >> low) & ((1 << result.width()) - 1)));
                }
                if (high + 1 < width)
                    assert(av.extract(width - 1, high + 1).concat(av.extract(high, 0)) == av);
            }
        }
    }
}

void wide_values() {
    const auto p32 = Integer(1) << 32;
    const auto p64 = Integer(1) << 64;
    const auto p128 = Integer(1) << 128;
    const auto p129 = Integer(1) << 129;
    const BitVector a(129, p128 + p64 + 3), b(129, p64 + p32 + 6);
    const BitVector zero(129), ones(129, -1), min(129, p128);
    assert(a.signed_value() == -p128 + p64 + 3);
    assert(BitVector(129, -(p129 + 3)) == BitVector(129, p129 - 3));
    assert(BitVector(129, -p129) == zero);
    assert(ones + BitVector(129, 1) == zero);
    assert(min * BitVector(129, 3) == min);
    assert((a & b).unsigned_value() == p64 + 2);
    assert((a | b).unsigned_value() == p128 + p64 + p32 + 7);
    assert((a ^ b).unsigned_value() == p128 + p32 + 5);
    assert((a | ~a) == ones && (a & ~a) == zero);
    assert(a.extract(128, 64) == BitVector(65, p64 + 1));
    assert(a.extract(128, 64).concat(a.extract(63, 0)) == a);
    assert(a.shl(BitVector(129, 64)) == BitVector(129, p128 + 3 * p64));
    assert(a.lshr(BitVector(129, 64)) == BitVector(129, p64 + 1));
    assert(a.ashr(BitVector(129, 64)) == BitVector(129, -p64 + 1));
    assert(a.shl(BitVector(129, p128)) == zero);
    assert(a.lshr(BitVector(129, p128)) == zero);
    assert(a.ashr(BitVector(129, p128)) == ones);
    assert(b.ashr(BitVector(129, p128)) == zero);
    assert(min.sdiv(ones) == min && min.srem(ones) == zero && min.smod(ones) == zero);

    const auto divisor = p32 + 3;
    const auto quotient = p64 + 5;
    const auto dividend = divisor * quotient + 1;
    const BitVector u(129, dividend), d(129, divisor);
    assert(u.udiv(d) == BitVector(129, quotient) && u.urem(d) == BitVector(129, 1));
    assert((-u).sdiv(d) == BitVector(129, -quotient));
    assert((-u).srem(d) == ones);
    assert((-u).smod(d) == BitVector(129, divisor - 1));
}

void validation() {
    expect_throw<std::invalid_argument>([] { (void)BitVector(0); });
    expect_throw<std::length_error>([] { (void)BitVector(BitVector::max_width + 1); });
    expect_throw<std::length_error>([] { (void)BitVector(std::numeric_limits<std::size_t>::max()); });
    const BitVector max(BitVector::max_width), a(8, 1), b(7, 1);
    assert(max.width() == BitVector::max_width);
    expect_throw<std::length_error>([&] { max.concat(a); });
    expect_throw<std::length_error>([&] { a.concat(max); });
    expect_throw<std::out_of_range>([&] { a.extract(8, 0); });
    expect_throw<std::out_of_range>([&] { a.extract(2, 3); });
    expect_throw<std::out_of_range>([&] { a.extract(7, std::numeric_limits<std::size_t>::max()); });
    assert(a != b);
    expect_throw<std::invalid_argument>([&] { a.unsigned_compare(b); });
    expect_throw<std::invalid_argument>([&] { a.signed_compare(b); });
    expect_throw<std::invalid_argument>([&] { (void)(a + b); });
    expect_throw<std::invalid_argument>([&] { (void)(a - b); });
    expect_throw<std::invalid_argument>([&] { (void)(a * b); });
    expect_throw<std::invalid_argument>([&] { (void)(a & b); });
    expect_throw<std::invalid_argument>([&] { (void)(a | b); });
    expect_throw<std::invalid_argument>([&] { (void)(a ^ b); });
    expect_throw<std::invalid_argument>([&] { a.shl(b); });
    expect_throw<std::invalid_argument>([&] { a.lshr(b); });
    expect_throw<std::invalid_argument>([&] { a.ashr(b); });
    expect_throw<std::invalid_argument>([&] { a.udiv(b); });
    expect_throw<std::invalid_argument>([&] { a.urem(b); });
    expect_throw<std::invalid_argument>([&] { a.sdiv(b); });
    expect_throw<std::invalid_argument>([&] { a.srem(b); });
    expect_throw<std::invalid_argument>([&] { a.smod(b); });

    BitVector source = a;
    BitVector dest(std::move(source));
    assert(dest == a && source == BitVector(a.width()));
    source = b;
    dest = std::move(source);
    assert(dest == b && source == BitVector(b.width()));
}

using smtlib2::CheckResult;
using smtlib2::Error;
using smtlib2::ErrorCategory;
using smtlib2::parse;

template<class F>
ErrorCategory error_category(F f) {
    try { f(); } catch (const Error& e) { return e.category(); }
    assert(false && "expected a categorized Error");
    return ErrorCategory::unspecified;
}

std::string decimal_literal_text(std::uint64_t value, unsigned width) {
    return "(_ bv" + std::to_string(value) + " " + std::to_string(width) + ")";
}

// z3 5.0.0 `get-value` results under QF_BV. The offline differential harness
// checked every ground operator over all operand pairs for widths 1..4 and
// spot checks at 8, 16 and 64; the table below retains its boundary cases,
// including zero divisors, min / -1, shifts at 0/width-1/width/>width,
// rotations at amounts >= width, and extension/extraction/repeat indices.
struct GroundCase { const char* text; unsigned width; std::uint64_t value; };
const GroundCase ground_cases[] = {
    {"(bvadd (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvadd/1/1
    {"(bvsub (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvsub/1/1
    {"(bvmul (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/bvmul/1/1
    {"(bvand (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/bvand/1/1
    {"(bvor (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/bvor/1/1
    {"(bvxor (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvxor/1/1
    {"(bvshl (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvshl/1/1
    {"(bvlshr (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvlshr/1/1
    {"(bvashr (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/bvashr/1/1
    {"(bvudiv (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/bvudiv/1/1
    {"(bvurem (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvurem/1/1
    {"(bvsdiv (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/bvsdiv/1/1
    {"(bvsrem (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvsrem/1/1
    {"(bvsmod (_ bv1 1) (_ bv1 1))", 1, 0ULL}, // w1/bvsmod/1/1
    {"(bvcomp (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/bvcomp/1/1
    {"(bvult (_ bv1 1) (_ bv1 1))", 0, 0ULL}, // w1/bvult/1/1
    {"(bvule (_ bv1 1) (_ bv1 1))", 0, 1ULL}, // w1/bvule/1/1
    {"(bvugt (_ bv1 1) (_ bv1 1))", 0, 0ULL}, // w1/bvugt/1/1
    {"(bvuge (_ bv1 1) (_ bv1 1))", 0, 1ULL}, // w1/bvuge/1/1
    {"(bvslt (_ bv1 1) (_ bv1 1))", 0, 0ULL}, // w1/bvslt/1/1
    {"(bvsle (_ bv1 1) (_ bv1 1))", 0, 1ULL}, // w1/bvsle/1/1
    {"(bvsgt (_ bv1 1) (_ bv1 1))", 0, 0ULL}, // w1/bvsgt/1/1
    {"(bvsge (_ bv1 1) (_ bv1 1))", 0, 1ULL}, // w1/bvsge/1/1
    {"(bvudiv (_ bv1 1) (_ bv0 1))", 1, 1ULL}, // w1/bvudiv/1/0
    {"(bvurem (_ bv1 1) (_ bv0 1))", 1, 1ULL}, // w1/bvurem/1/0
    {"(bvsdiv (_ bv1 1) (_ bv0 1))", 1, 1ULL}, // w1/bvsdiv/1/0
    {"(bvsrem (_ bv1 1) (_ bv0 1))", 1, 1ULL}, // w1/bvsrem/1/0
    {"(bvsmod (_ bv1 1) (_ bv0 1))", 1, 1ULL}, // w1/bvsmod/1/0
    {"(bvshl (_ bv0 1) (_ bv0 1))", 1, 0ULL}, // w1/bvshl/0/0
    {"(bvshl (_ bv0 1) (_ bv1 1))", 1, 0ULL}, // w1/bvshl/0/1
    {"(bvlshr (_ bv0 1) (_ bv0 1))", 1, 0ULL}, // w1/bvlshr/0/0
    {"(bvlshr (_ bv0 1) (_ bv1 1))", 1, 0ULL}, // w1/bvlshr/0/1
    {"(bvashr (_ bv0 1) (_ bv0 1))", 1, 0ULL}, // w1/bvashr/0/0
    {"(bvashr (_ bv0 1) (_ bv1 1))", 1, 0ULL}, // w1/bvashr/0/1
    {"((_ rotate_left 0) (_ bv1 1))", 1, 1ULL}, // w1/rotl/0/1
    {"((_ rotate_left 1) (_ bv1 1))", 1, 1ULL}, // w1/rotl/1/1
    {"((_ rotate_left 2) (_ bv1 1))", 1, 1ULL}, // w1/rotl/2/1
    {"((_ rotate_left 1000) (_ bv1 1))", 1, 1ULL}, // w1/rotl/1000/1
    {"((_ rotate_right 0) (_ bv1 1))", 1, 1ULL}, // w1/rotr/0/1
    {"((_ rotate_right 1) (_ bv1 1))", 1, 1ULL}, // w1/rotr/1/1
    {"((_ rotate_right 2) (_ bv1 1))", 1, 1ULL}, // w1/rotr/2/1
    {"((_ rotate_right 1000) (_ bv1 1))", 1, 1ULL}, // w1/rotr/1000/1
    {"((_ extract 0 0) (_ bv1 1))", 1, 1ULL}, // w1/extract/0/0/1
    {"((_ extract 0 0) (_ bv1 1))", 1, 1ULL}, // w1/extract/0/0/1
    {"((_ extract 0 0) (_ bv1 1))", 1, 1ULL}, // w1/extract/0/0/1
    {"((_ zero_extend 0) (_ bv1 1))", 1, 1ULL}, // w1/zext/0/1
    {"((_ sign_extend 0) (_ bv1 1))", 1, 1ULL}, // w1/sext/0/1
    {"((_ zero_extend 1) (_ bv1 1))", 2, 1ULL}, // w1/zext/1/1
    {"((_ sign_extend 1) (_ bv1 1))", 2, 3ULL}, // w1/sext/1/1
    {"((_ zero_extend 62) (_ bv1 1))", 63, 1ULL}, // w1/zext/62/1
    {"((_ sign_extend 62) (_ bv1 1))", 63, 9223372036854775807ULL}, // w1/sext/62/1
    {"((_ zero_extend 63) (_ bv1 1))", 64, 1ULL}, // w1/zext/63/1
    {"((_ sign_extend 63) (_ bv1 1))", 64, 18446744073709551615ULL}, // w1/sext/63/1
    {"((_ repeat 1) (_ bv1 1))", 1, 1ULL}, // w1/repeat/1/1
    {"((_ repeat 64) (_ bv1 1))", 64, 18446744073709551615ULL}, // w1/repeat/64/1
    {"(concat (_ bv1 1) (_ bv1 1))", 2, 3ULL}, // w1/concat/1/1
    {"(bvnot (_ bv1 1))", 1, 0ULL}, // w1/bvnot/1
    {"(bvneg (_ bv1 1))", 1, 1ULL}, // w1/bvneg/1
    {"(= (_ bv1 1) (_ bv1 1))", 0, 1ULL}, // w1/eq/1/1
    {"(distinct (_ bv1 1) (_ bv1 1))", 0, 0ULL}, // w1/distinct/1/1
    {"(ite true (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/ite-true/1/1
    {"(ite false (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/ite-false/1/1
    {"(ite (bvult (_ bv1 1) (_ bv1 1)) (_ bv1 1) (_ bv1 1))", 1, 1ULL}, // w1/ite-cmp/1/1
    {"(not (bvult (_ bv1 1) (_ bv1 1)))", 0, 1ULL}, // w1/not/1
    {"(and (bvule (_ bv1 1) (_ bv1 1)) (bvuge (_ bv1 1) (_ bv1 1)))", 0, 1ULL}, // w1/and/1
    {"(or (bvugt (_ bv1 1) (_ bv1 1)) (bvslt (_ bv1 1) (_ bv1 1)))", 0, 0ULL}, // w1/or/1
    {"(xor (bvult (_ bv1 1) (_ bv1 1)) (bvslt (_ bv1 1) (_ bv1 1)))", 0, 0ULL}, // w1/xor/1
    {"(=> (bvult (_ bv1 1) (_ bv1 1)) (bvslt (_ bv1 1) (_ bv1 1)))", 0, 1ULL}, // w1/implies/1
    {"(bvadd (_ bv2 2) (_ bv3 2))", 2, 1ULL}, // w2/bvadd/2/3
    {"(bvsub (_ bv2 2) (_ bv3 2))", 2, 3ULL}, // w2/bvsub/2/3
    {"(bvmul (_ bv2 2) (_ bv3 2))", 2, 2ULL}, // w2/bvmul/2/3
    {"(bvand (_ bv2 2) (_ bv3 2))", 2, 2ULL}, // w2/bvand/2/3
    {"(bvor (_ bv2 2) (_ bv3 2))", 2, 3ULL}, // w2/bvor/2/3
    {"(bvxor (_ bv2 2) (_ bv3 2))", 2, 1ULL}, // w2/bvxor/2/3
    {"(bvshl (_ bv2 2) (_ bv3 2))", 2, 0ULL}, // w2/bvshl/2/3
    {"(bvlshr (_ bv2 2) (_ bv3 2))", 2, 0ULL}, // w2/bvlshr/2/3
    {"(bvashr (_ bv2 2) (_ bv3 2))", 2, 3ULL}, // w2/bvashr/2/3
    {"(bvudiv (_ bv2 2) (_ bv3 2))", 2, 0ULL}, // w2/bvudiv/2/3
    {"(bvurem (_ bv2 2) (_ bv3 2))", 2, 2ULL}, // w2/bvurem/2/3
    {"(bvsdiv (_ bv2 2) (_ bv3 2))", 2, 2ULL}, // w2/bvsdiv/2/3
    {"(bvsrem (_ bv2 2) (_ bv3 2))", 2, 0ULL}, // w2/bvsrem/2/3
    {"(bvsmod (_ bv2 2) (_ bv3 2))", 2, 0ULL}, // w2/bvsmod/2/3
    {"(bvcomp (_ bv2 2) (_ bv3 2))", 1, 0ULL}, // w2/bvcomp/2/3
    {"(bvult (_ bv2 2) (_ bv3 2))", 0, 1ULL}, // w2/bvult/2/3
    {"(bvule (_ bv2 2) (_ bv3 2))", 0, 1ULL}, // w2/bvule/2/3
    {"(bvugt (_ bv2 2) (_ bv3 2))", 0, 0ULL}, // w2/bvugt/2/3
    {"(bvuge (_ bv2 2) (_ bv3 2))", 0, 0ULL}, // w2/bvuge/2/3
    {"(bvslt (_ bv2 2) (_ bv3 2))", 0, 1ULL}, // w2/bvslt/2/3
    {"(bvsle (_ bv2 2) (_ bv3 2))", 0, 1ULL}, // w2/bvsle/2/3
    {"(bvsgt (_ bv2 2) (_ bv3 2))", 0, 0ULL}, // w2/bvsgt/2/3
    {"(bvsge (_ bv2 2) (_ bv3 2))", 0, 0ULL}, // w2/bvsge/2/3
    {"(bvudiv (_ bv2 2) (_ bv0 2))", 2, 3ULL}, // w2/bvudiv/2/0
    {"(bvurem (_ bv2 2) (_ bv0 2))", 2, 2ULL}, // w2/bvurem/2/0
    {"(bvsdiv (_ bv2 2) (_ bv0 2))", 2, 1ULL}, // w2/bvsdiv/2/0
    {"(bvsrem (_ bv2 2) (_ bv0 2))", 2, 2ULL}, // w2/bvsrem/2/0
    {"(bvsmod (_ bv2 2) (_ bv0 2))", 2, 2ULL}, // w2/bvsmod/2/0
    {"(bvshl (_ bv0 2) (_ bv0 2))", 2, 0ULL}, // w2/bvshl/0/0
    {"(bvshl (_ bv0 2) (_ bv1 2))", 2, 0ULL}, // w2/bvshl/0/1
    {"(bvshl (_ bv0 2) (_ bv2 2))", 2, 0ULL}, // w2/bvshl/0/2
    {"(bvshl (_ bv0 2) (_ bv3 2))", 2, 0ULL}, // w2/bvshl/0/3
    {"(bvlshr (_ bv0 2) (_ bv0 2))", 2, 0ULL}, // w2/bvlshr/0/0
    {"(bvlshr (_ bv0 2) (_ bv1 2))", 2, 0ULL}, // w2/bvlshr/0/1
    {"(bvlshr (_ bv0 2) (_ bv2 2))", 2, 0ULL}, // w2/bvlshr/0/2
    {"(bvlshr (_ bv0 2) (_ bv3 2))", 2, 0ULL}, // w2/bvlshr/0/3
    {"(bvashr (_ bv0 2) (_ bv0 2))", 2, 0ULL}, // w2/bvashr/0/0
    {"(bvashr (_ bv0 2) (_ bv1 2))", 2, 0ULL}, // w2/bvashr/0/1
    {"(bvashr (_ bv0 2) (_ bv2 2))", 2, 0ULL}, // w2/bvashr/0/2
    {"(bvashr (_ bv0 2) (_ bv3 2))", 2, 0ULL}, // w2/bvashr/0/3
    {"((_ rotate_left 0) (_ bv2 2))", 2, 2ULL}, // w2/rotl/0/2
    {"((_ rotate_left 1) (_ bv2 2))", 2, 1ULL}, // w2/rotl/1/2
    {"((_ rotate_left 2) (_ bv2 2))", 2, 2ULL}, // w2/rotl/2/2
    {"((_ rotate_left 3) (_ bv2 2))", 2, 1ULL}, // w2/rotl/3/2
    {"((_ rotate_left 4) (_ bv2 2))", 2, 2ULL}, // w2/rotl/4/2
    {"((_ rotate_left 1000) (_ bv2 2))", 2, 2ULL}, // w2/rotl/1000/2
    {"((_ rotate_right 0) (_ bv2 2))", 2, 2ULL}, // w2/rotr/0/2
    {"((_ rotate_right 1) (_ bv2 2))", 2, 1ULL}, // w2/rotr/1/2
    {"((_ rotate_right 2) (_ bv2 2))", 2, 2ULL}, // w2/rotr/2/2
    {"((_ rotate_right 3) (_ bv2 2))", 2, 1ULL}, // w2/rotr/3/2
    {"((_ rotate_right 4) (_ bv2 2))", 2, 2ULL}, // w2/rotr/4/2
    {"((_ rotate_right 1000) (_ bv2 2))", 2, 2ULL}, // w2/rotr/1000/2
    {"((_ extract 0 0) (_ bv2 2))", 1, 0ULL}, // w2/extract/0/0/2
    {"((_ extract 1 1) (_ bv2 2))", 1, 1ULL}, // w2/extract/1/1/2
    {"((_ extract 1 0) (_ bv2 2))", 2, 2ULL}, // w2/extract/1/0/2
    {"((_ zero_extend 0) (_ bv2 2))", 2, 2ULL}, // w2/zext/0/2
    {"((_ sign_extend 0) (_ bv2 2))", 2, 2ULL}, // w2/sext/0/2
    {"((_ zero_extend 1) (_ bv2 2))", 3, 2ULL}, // w2/zext/1/2
    {"((_ sign_extend 1) (_ bv2 2))", 3, 6ULL}, // w2/sext/1/2
    {"((_ zero_extend 61) (_ bv2 2))", 63, 2ULL}, // w2/zext/61/2
    {"((_ sign_extend 61) (_ bv2 2))", 63, 9223372036854775806ULL}, // w2/sext/61/2
    {"((_ zero_extend 62) (_ bv2 2))", 64, 2ULL}, // w2/zext/62/2
    {"((_ sign_extend 62) (_ bv2 2))", 64, 18446744073709551614ULL}, // w2/sext/62/2
    {"((_ repeat 1) (_ bv2 2))", 2, 2ULL}, // w2/repeat/1/2
    {"((_ repeat 32) (_ bv2 2))", 64, 12297829382473034410ULL}, // w2/repeat/32/2
    {"(concat (_ bv2 2) (_ bv3 2))", 4, 11ULL}, // w2/concat/2/3
    {"(bvnot (_ bv2 2))", 2, 1ULL}, // w2/bvnot/2
    {"(bvneg (_ bv2 2))", 2, 2ULL}, // w2/bvneg/2
    {"(= (_ bv2 2) (_ bv3 2))", 0, 0ULL}, // w2/eq/2/3
    {"(distinct (_ bv2 2) (_ bv3 2))", 0, 1ULL}, // w2/distinct/2/3
    {"(ite true (_ bv2 2) (_ bv3 2))", 2, 2ULL}, // w2/ite-true/2/3
    {"(ite false (_ bv2 2) (_ bv3 2))", 2, 3ULL}, // w2/ite-false/2/3
    {"(ite (bvult (_ bv2 2) (_ bv3 2)) (_ bv2 2) (_ bv3 2))", 2, 2ULL}, // w2/ite-cmp/2/3
    {"(not (bvult (_ bv2 2) (_ bv2 2)))", 0, 1ULL}, // w2/not/2
    {"(and (bvule (_ bv2 2) (_ bv2 2)) (bvuge (_ bv2 2) (_ bv2 2)))", 0, 1ULL}, // w2/and/2
    {"(or (bvugt (_ bv2 2) (_ bv2 2)) (bvslt (_ bv2 2) (_ bv2 2)))", 0, 0ULL}, // w2/or/2
    {"(xor (bvult (_ bv2 2) (_ bv2 2)) (bvslt (_ bv2 2) (_ bv2 2)))", 0, 0ULL}, // w2/xor/2
    {"(=> (bvult (_ bv2 2) (_ bv2 2)) (bvslt (_ bv2 2) (_ bv2 2)))", 0, 1ULL}, // w2/implies/2
    {"(bvadd (_ bv4 3) (_ bv7 3))", 3, 3ULL}, // w3/bvadd/4/7
    {"(bvsub (_ bv4 3) (_ bv7 3))", 3, 5ULL}, // w3/bvsub/4/7
    {"(bvmul (_ bv4 3) (_ bv7 3))", 3, 4ULL}, // w3/bvmul/4/7
    {"(bvand (_ bv4 3) (_ bv7 3))", 3, 4ULL}, // w3/bvand/4/7
    {"(bvor (_ bv4 3) (_ bv7 3))", 3, 7ULL}, // w3/bvor/4/7
    {"(bvxor (_ bv4 3) (_ bv7 3))", 3, 3ULL}, // w3/bvxor/4/7
    {"(bvshl (_ bv4 3) (_ bv7 3))", 3, 0ULL}, // w3/bvshl/4/7
    {"(bvlshr (_ bv4 3) (_ bv7 3))", 3, 0ULL}, // w3/bvlshr/4/7
    {"(bvashr (_ bv4 3) (_ bv7 3))", 3, 7ULL}, // w3/bvashr/4/7
    {"(bvudiv (_ bv4 3) (_ bv7 3))", 3, 0ULL}, // w3/bvudiv/4/7
    {"(bvurem (_ bv4 3) (_ bv7 3))", 3, 4ULL}, // w3/bvurem/4/7
    {"(bvsdiv (_ bv4 3) (_ bv7 3))", 3, 4ULL}, // w3/bvsdiv/4/7
    {"(bvsrem (_ bv4 3) (_ bv7 3))", 3, 0ULL}, // w3/bvsrem/4/7
    {"(bvsmod (_ bv4 3) (_ bv7 3))", 3, 0ULL}, // w3/bvsmod/4/7
    {"(bvcomp (_ bv4 3) (_ bv7 3))", 1, 0ULL}, // w3/bvcomp/4/7
    {"(bvult (_ bv4 3) (_ bv7 3))", 0, 1ULL}, // w3/bvult/4/7
    {"(bvule (_ bv4 3) (_ bv7 3))", 0, 1ULL}, // w3/bvule/4/7
    {"(bvugt (_ bv4 3) (_ bv7 3))", 0, 0ULL}, // w3/bvugt/4/7
    {"(bvuge (_ bv4 3) (_ bv7 3))", 0, 0ULL}, // w3/bvuge/4/7
    {"(bvslt (_ bv4 3) (_ bv7 3))", 0, 1ULL}, // w3/bvslt/4/7
    {"(bvsle (_ bv4 3) (_ bv7 3))", 0, 1ULL}, // w3/bvsle/4/7
    {"(bvsgt (_ bv4 3) (_ bv7 3))", 0, 0ULL}, // w3/bvsgt/4/7
    {"(bvsge (_ bv4 3) (_ bv7 3))", 0, 0ULL}, // w3/bvsge/4/7
    {"(bvudiv (_ bv4 3) (_ bv0 3))", 3, 7ULL}, // w3/bvudiv/4/0
    {"(bvurem (_ bv4 3) (_ bv0 3))", 3, 4ULL}, // w3/bvurem/4/0
    {"(bvsdiv (_ bv4 3) (_ bv0 3))", 3, 1ULL}, // w3/bvsdiv/4/0
    {"(bvsrem (_ bv4 3) (_ bv0 3))", 3, 4ULL}, // w3/bvsrem/4/0
    {"(bvsmod (_ bv4 3) (_ bv0 3))", 3, 4ULL}, // w3/bvsmod/4/0
    {"(bvshl (_ bv0 3) (_ bv0 3))", 3, 0ULL}, // w3/bvshl/0/0
    {"(bvshl (_ bv0 3) (_ bv2 3))", 3, 0ULL}, // w3/bvshl/0/2
    {"(bvshl (_ bv0 3) (_ bv3 3))", 3, 0ULL}, // w3/bvshl/0/3
    {"(bvshl (_ bv0 3) (_ bv4 3))", 3, 0ULL}, // w3/bvshl/0/4
    {"(bvshl (_ bv0 3) (_ bv7 3))", 3, 0ULL}, // w3/bvshl/0/7
    {"(bvlshr (_ bv0 3) (_ bv0 3))", 3, 0ULL}, // w3/bvlshr/0/0
    {"(bvlshr (_ bv0 3) (_ bv2 3))", 3, 0ULL}, // w3/bvlshr/0/2
    {"(bvlshr (_ bv0 3) (_ bv3 3))", 3, 0ULL}, // w3/bvlshr/0/3
    {"(bvlshr (_ bv0 3) (_ bv4 3))", 3, 0ULL}, // w3/bvlshr/0/4
    {"(bvlshr (_ bv0 3) (_ bv7 3))", 3, 0ULL}, // w3/bvlshr/0/7
    {"(bvashr (_ bv0 3) (_ bv0 3))", 3, 0ULL}, // w3/bvashr/0/0
    {"(bvashr (_ bv0 3) (_ bv2 3))", 3, 0ULL}, // w3/bvashr/0/2
    {"(bvashr (_ bv0 3) (_ bv3 3))", 3, 0ULL}, // w3/bvashr/0/3
    {"(bvashr (_ bv0 3) (_ bv4 3))", 3, 0ULL}, // w3/bvashr/0/4
    {"(bvashr (_ bv0 3) (_ bv7 3))", 3, 0ULL}, // w3/bvashr/0/7
    {"((_ rotate_left 0) (_ bv4 3))", 3, 4ULL}, // w3/rotl/0/4
    {"((_ rotate_left 2) (_ bv4 3))", 3, 2ULL}, // w3/rotl/2/4
    {"((_ rotate_left 3) (_ bv4 3))", 3, 4ULL}, // w3/rotl/3/4
    {"((_ rotate_left 4) (_ bv4 3))", 3, 1ULL}, // w3/rotl/4/4
    {"((_ rotate_left 6) (_ bv4 3))", 3, 4ULL}, // w3/rotl/6/4
    {"((_ rotate_left 1000) (_ bv4 3))", 3, 1ULL}, // w3/rotl/1000/4
    {"((_ rotate_right 0) (_ bv4 3))", 3, 4ULL}, // w3/rotr/0/4
    {"((_ rotate_right 2) (_ bv4 3))", 3, 1ULL}, // w3/rotr/2/4
    {"((_ rotate_right 3) (_ bv4 3))", 3, 4ULL}, // w3/rotr/3/4
    {"((_ rotate_right 4) (_ bv4 3))", 3, 2ULL}, // w3/rotr/4/4
    {"((_ rotate_right 6) (_ bv4 3))", 3, 4ULL}, // w3/rotr/6/4
    {"((_ rotate_right 1000) (_ bv4 3))", 3, 2ULL}, // w3/rotr/1000/4
    {"((_ extract 0 0) (_ bv4 3))", 1, 0ULL}, // w3/extract/0/0/4
    {"((_ extract 2 2) (_ bv4 3))", 1, 1ULL}, // w3/extract/2/2/4
    {"((_ extract 2 0) (_ bv4 3))", 3, 4ULL}, // w3/extract/2/0/4
    {"((_ extract 1 1) (_ bv4 3))", 1, 0ULL}, // w3/extract/1/1/4
    {"((_ zero_extend 0) (_ bv4 3))", 3, 4ULL}, // w3/zext/0/4
    {"((_ sign_extend 0) (_ bv4 3))", 3, 4ULL}, // w3/sext/0/4
    {"((_ zero_extend 1) (_ bv4 3))", 4, 4ULL}, // w3/zext/1/4
    {"((_ sign_extend 1) (_ bv4 3))", 4, 12ULL}, // w3/sext/1/4
    {"((_ zero_extend 60) (_ bv4 3))", 63, 4ULL}, // w3/zext/60/4
    {"((_ sign_extend 60) (_ bv4 3))", 63, 9223372036854775804ULL}, // w3/sext/60/4
    {"((_ zero_extend 61) (_ bv4 3))", 64, 4ULL}, // w3/zext/61/4
    {"((_ sign_extend 61) (_ bv4 3))", 64, 18446744073709551612ULL}, // w3/sext/61/4
    {"((_ repeat 1) (_ bv4 3))", 3, 4ULL}, // w3/repeat/1/4
    {"((_ repeat 21) (_ bv4 3))", 63, 5270498306774157604ULL}, // w3/repeat/21/4
    {"(concat (_ bv4 3) (_ bv7 3))", 6, 39ULL}, // w3/concat/4/7
    {"(bvnot (_ bv4 3))", 3, 3ULL}, // w3/bvnot/4
    {"(bvneg (_ bv4 3))", 3, 4ULL}, // w3/bvneg/4
    {"(= (_ bv4 3) (_ bv7 3))", 0, 0ULL}, // w3/eq/4/7
    {"(distinct (_ bv4 3) (_ bv7 3))", 0, 1ULL}, // w3/distinct/4/7
    {"(ite true (_ bv4 3) (_ bv7 3))", 3, 4ULL}, // w3/ite-true/4/7
    {"(ite false (_ bv4 3) (_ bv7 3))", 3, 7ULL}, // w3/ite-false/4/7
    {"(ite (bvult (_ bv4 3) (_ bv7 3)) (_ bv4 3) (_ bv7 3))", 3, 4ULL}, // w3/ite-cmp/4/7
    {"(not (bvult (_ bv4 3) (_ bv4 3)))", 0, 1ULL}, // w3/not/4
    {"(and (bvule (_ bv4 3) (_ bv4 3)) (bvuge (_ bv4 3) (_ bv4 3)))", 0, 1ULL}, // w3/and/4
    {"(or (bvugt (_ bv4 3) (_ bv4 3)) (bvslt (_ bv4 3) (_ bv4 3)))", 0, 0ULL}, // w3/or/4
    {"(xor (bvult (_ bv4 3) (_ bv4 3)) (bvslt (_ bv4 3) (_ bv4 3)))", 0, 0ULL}, // w3/xor/4
    {"(=> (bvult (_ bv4 3) (_ bv4 3)) (bvslt (_ bv4 3) (_ bv4 3)))", 0, 1ULL}, // w3/implies/4
    {"(bvadd (_ bv8 4) (_ bv15 4))", 4, 7ULL}, // w4/bvadd/8/15
    {"(bvsub (_ bv8 4) (_ bv15 4))", 4, 9ULL}, // w4/bvsub/8/15
    {"(bvmul (_ bv8 4) (_ bv15 4))", 4, 8ULL}, // w4/bvmul/8/15
    {"(bvand (_ bv8 4) (_ bv15 4))", 4, 8ULL}, // w4/bvand/8/15
    {"(bvor (_ bv8 4) (_ bv15 4))", 4, 15ULL}, // w4/bvor/8/15
    {"(bvxor (_ bv8 4) (_ bv15 4))", 4, 7ULL}, // w4/bvxor/8/15
    {"(bvshl (_ bv8 4) (_ bv15 4))", 4, 0ULL}, // w4/bvshl/8/15
    {"(bvlshr (_ bv8 4) (_ bv15 4))", 4, 0ULL}, // w4/bvlshr/8/15
    {"(bvashr (_ bv8 4) (_ bv15 4))", 4, 15ULL}, // w4/bvashr/8/15
    {"(bvudiv (_ bv8 4) (_ bv15 4))", 4, 0ULL}, // w4/bvudiv/8/15
    {"(bvurem (_ bv8 4) (_ bv15 4))", 4, 8ULL}, // w4/bvurem/8/15
    {"(bvsdiv (_ bv8 4) (_ bv15 4))", 4, 8ULL}, // w4/bvsdiv/8/15
    {"(bvsrem (_ bv8 4) (_ bv15 4))", 4, 0ULL}, // w4/bvsrem/8/15
    {"(bvsmod (_ bv8 4) (_ bv15 4))", 4, 0ULL}, // w4/bvsmod/8/15
    {"(bvcomp (_ bv8 4) (_ bv15 4))", 1, 0ULL}, // w4/bvcomp/8/15
    {"(bvult (_ bv8 4) (_ bv15 4))", 0, 1ULL}, // w4/bvult/8/15
    {"(bvule (_ bv8 4) (_ bv15 4))", 0, 1ULL}, // w4/bvule/8/15
    {"(bvugt (_ bv8 4) (_ bv15 4))", 0, 0ULL}, // w4/bvugt/8/15
    {"(bvuge (_ bv8 4) (_ bv15 4))", 0, 0ULL}, // w4/bvuge/8/15
    {"(bvslt (_ bv8 4) (_ bv15 4))", 0, 1ULL}, // w4/bvslt/8/15
    {"(bvsle (_ bv8 4) (_ bv15 4))", 0, 1ULL}, // w4/bvsle/8/15
    {"(bvsgt (_ bv8 4) (_ bv15 4))", 0, 0ULL}, // w4/bvsgt/8/15
    {"(bvsge (_ bv8 4) (_ bv15 4))", 0, 0ULL}, // w4/bvsge/8/15
    {"(bvudiv (_ bv8 4) (_ bv0 4))", 4, 15ULL}, // w4/bvudiv/8/0
    {"(bvurem (_ bv8 4) (_ bv0 4))", 4, 8ULL}, // w4/bvurem/8/0
    {"(bvsdiv (_ bv8 4) (_ bv0 4))", 4, 1ULL}, // w4/bvsdiv/8/0
    {"(bvsrem (_ bv8 4) (_ bv0 4))", 4, 8ULL}, // w4/bvsrem/8/0
    {"(bvsmod (_ bv8 4) (_ bv0 4))", 4, 8ULL}, // w4/bvsmod/8/0
    {"(bvshl (_ bv0 4) (_ bv0 4))", 4, 0ULL}, // w4/bvshl/0/0
    {"(bvshl (_ bv0 4) (_ bv3 4))", 4, 0ULL}, // w4/bvshl/0/3
    {"(bvshl (_ bv0 4) (_ bv4 4))", 4, 0ULL}, // w4/bvshl/0/4
    {"(bvshl (_ bv0 4) (_ bv5 4))", 4, 0ULL}, // w4/bvshl/0/5
    {"(bvshl (_ bv0 4) (_ bv15 4))", 4, 0ULL}, // w4/bvshl/0/15
    {"(bvlshr (_ bv0 4) (_ bv0 4))", 4, 0ULL}, // w4/bvlshr/0/0
    {"(bvlshr (_ bv0 4) (_ bv3 4))", 4, 0ULL}, // w4/bvlshr/0/3
    {"(bvlshr (_ bv0 4) (_ bv4 4))", 4, 0ULL}, // w4/bvlshr/0/4
    {"(bvlshr (_ bv0 4) (_ bv5 4))", 4, 0ULL}, // w4/bvlshr/0/5
    {"(bvlshr (_ bv0 4) (_ bv15 4))", 4, 0ULL}, // w4/bvlshr/0/15
    {"(bvashr (_ bv0 4) (_ bv0 4))", 4, 0ULL}, // w4/bvashr/0/0
    {"(bvashr (_ bv0 4) (_ bv3 4))", 4, 0ULL}, // w4/bvashr/0/3
    {"(bvashr (_ bv0 4) (_ bv4 4))", 4, 0ULL}, // w4/bvashr/0/4
    {"(bvashr (_ bv0 4) (_ bv5 4))", 4, 0ULL}, // w4/bvashr/0/5
    {"(bvashr (_ bv0 4) (_ bv15 4))", 4, 0ULL}, // w4/bvashr/0/15
    {"((_ rotate_left 0) (_ bv8 4))", 4, 8ULL}, // w4/rotl/0/8
    {"((_ rotate_left 3) (_ bv8 4))", 4, 4ULL}, // w4/rotl/3/8
    {"((_ rotate_left 4) (_ bv8 4))", 4, 8ULL}, // w4/rotl/4/8
    {"((_ rotate_left 5) (_ bv8 4))", 4, 1ULL}, // w4/rotl/5/8
    {"((_ rotate_left 8) (_ bv8 4))", 4, 8ULL}, // w4/rotl/8/8
    {"((_ rotate_left 1000) (_ bv8 4))", 4, 8ULL}, // w4/rotl/1000/8
    {"((_ rotate_right 0) (_ bv8 4))", 4, 8ULL}, // w4/rotr/0/8
    {"((_ rotate_right 3) (_ bv8 4))", 4, 1ULL}, // w4/rotr/3/8
    {"((_ rotate_right 4) (_ bv8 4))", 4, 8ULL}, // w4/rotr/4/8
    {"((_ rotate_right 5) (_ bv8 4))", 4, 4ULL}, // w4/rotr/5/8
    {"((_ rotate_right 8) (_ bv8 4))", 4, 8ULL}, // w4/rotr/8/8
    {"((_ rotate_right 1000) (_ bv8 4))", 4, 8ULL}, // w4/rotr/1000/8
    {"((_ extract 0 0) (_ bv8 4))", 1, 0ULL}, // w4/extract/0/0/8
    {"((_ extract 3 3) (_ bv8 4))", 1, 1ULL}, // w4/extract/3/3/8
    {"((_ extract 3 0) (_ bv8 4))", 4, 8ULL}, // w4/extract/3/0/8
    {"((_ extract 2 1) (_ bv8 4))", 2, 0ULL}, // w4/extract/2/1/8
    {"((_ zero_extend 0) (_ bv8 4))", 4, 8ULL}, // w4/zext/0/8
    {"((_ sign_extend 0) (_ bv8 4))", 4, 8ULL}, // w4/sext/0/8
    {"((_ zero_extend 1) (_ bv8 4))", 5, 8ULL}, // w4/zext/1/8
    {"((_ sign_extend 1) (_ bv8 4))", 5, 24ULL}, // w4/sext/1/8
    {"((_ zero_extend 59) (_ bv8 4))", 63, 8ULL}, // w4/zext/59/8
    {"((_ sign_extend 59) (_ bv8 4))", 63, 9223372036854775800ULL}, // w4/sext/59/8
    {"((_ zero_extend 60) (_ bv8 4))", 64, 8ULL}, // w4/zext/60/8
    {"((_ sign_extend 60) (_ bv8 4))", 64, 18446744073709551608ULL}, // w4/sext/60/8
    {"((_ repeat 1) (_ bv8 4))", 4, 8ULL}, // w4/repeat/1/8
    {"((_ repeat 16) (_ bv8 4))", 64, 9838263505978427528ULL}, // w4/repeat/16/8
    {"(concat (_ bv8 4) (_ bv15 4))", 8, 143ULL}, // w4/concat/8/15
    {"(bvnot (_ bv8 4))", 4, 7ULL}, // w4/bvnot/8
    {"(bvneg (_ bv8 4))", 4, 8ULL}, // w4/bvneg/8
    {"(= (_ bv8 4) (_ bv15 4))", 0, 0ULL}, // w4/eq/8/15
    {"(distinct (_ bv8 4) (_ bv15 4))", 0, 1ULL}, // w4/distinct/8/15
    {"(ite true (_ bv8 4) (_ bv15 4))", 4, 8ULL}, // w4/ite-true/8/15
    {"(ite false (_ bv8 4) (_ bv15 4))", 4, 15ULL}, // w4/ite-false/8/15
    {"(ite (bvult (_ bv8 4) (_ bv15 4)) (_ bv8 4) (_ bv15 4))", 4, 8ULL}, // w4/ite-cmp/8/15
    {"(not (bvult (_ bv8 4) (_ bv8 4)))", 0, 1ULL}, // w4/not/8
    {"(and (bvule (_ bv8 4) (_ bv8 4)) (bvuge (_ bv8 4) (_ bv8 4)))", 0, 1ULL}, // w4/and/8
    {"(or (bvugt (_ bv8 4) (_ bv8 4)) (bvslt (_ bv8 4) (_ bv8 4)))", 0, 0ULL}, // w4/or/8
    {"(xor (bvult (_ bv8 4) (_ bv8 4)) (bvslt (_ bv8 4) (_ bv8 4)))", 0, 0ULL}, // w4/xor/8
    {"(=> (bvult (_ bv8 4) (_ bv8 4)) (bvslt (_ bv8 4) (_ bv8 4)))", 0, 1ULL}, // w4/implies/8
    {"(bvadd (_ bv128 8) (_ bv255 8))", 8, 127ULL}, // w8/bvadd/128/255
    {"(bvsub (_ bv128 8) (_ bv255 8))", 8, 129ULL}, // w8/bvsub/128/255
    {"(bvmul (_ bv128 8) (_ bv255 8))", 8, 128ULL}, // w8/bvmul/128/255
    {"(bvand (_ bv128 8) (_ bv255 8))", 8, 128ULL}, // w8/bvand/128/255
    {"(bvor (_ bv128 8) (_ bv255 8))", 8, 255ULL}, // w8/bvor/128/255
    {"(bvxor (_ bv128 8) (_ bv255 8))", 8, 127ULL}, // w8/bvxor/128/255
    {"(bvshl (_ bv128 8) (_ bv255 8))", 8, 0ULL}, // w8/bvshl/128/255
    {"(bvlshr (_ bv128 8) (_ bv255 8))", 8, 0ULL}, // w8/bvlshr/128/255
    {"(bvashr (_ bv128 8) (_ bv255 8))", 8, 255ULL}, // w8/bvashr/128/255
    {"(bvudiv (_ bv128 8) (_ bv255 8))", 8, 0ULL}, // w8/bvudiv/128/255
    {"(bvurem (_ bv128 8) (_ bv255 8))", 8, 128ULL}, // w8/bvurem/128/255
    {"(bvsdiv (_ bv128 8) (_ bv255 8))", 8, 128ULL}, // w8/bvsdiv/128/255
    {"(bvsrem (_ bv128 8) (_ bv255 8))", 8, 0ULL}, // w8/bvsrem/128/255
    {"(bvsmod (_ bv128 8) (_ bv255 8))", 8, 0ULL}, // w8/bvsmod/128/255
    {"(bvcomp (_ bv128 8) (_ bv255 8))", 1, 0ULL}, // w8/bvcomp/128/255
    {"(bvult (_ bv128 8) (_ bv255 8))", 0, 1ULL}, // w8/bvult/128/255
    {"(bvule (_ bv128 8) (_ bv255 8))", 0, 1ULL}, // w8/bvule/128/255
    {"(bvugt (_ bv128 8) (_ bv255 8))", 0, 0ULL}, // w8/bvugt/128/255
    {"(bvuge (_ bv128 8) (_ bv255 8))", 0, 0ULL}, // w8/bvuge/128/255
    {"(bvslt (_ bv128 8) (_ bv255 8))", 0, 1ULL}, // w8/bvslt/128/255
    {"(bvsle (_ bv128 8) (_ bv255 8))", 0, 1ULL}, // w8/bvsle/128/255
    {"(bvsgt (_ bv128 8) (_ bv255 8))", 0, 0ULL}, // w8/bvsgt/128/255
    {"(bvsge (_ bv128 8) (_ bv255 8))", 0, 0ULL}, // w8/bvsge/128/255
    {"(bvudiv (_ bv128 8) (_ bv0 8))", 8, 255ULL}, // w8/bvudiv/128/0
    {"(bvurem (_ bv128 8) (_ bv0 8))", 8, 128ULL}, // w8/bvurem/128/0
    {"(bvsdiv (_ bv128 8) (_ bv0 8))", 8, 1ULL}, // w8/bvsdiv/128/0
    {"(bvsrem (_ bv128 8) (_ bv0 8))", 8, 128ULL}, // w8/bvsrem/128/0
    {"(bvsmod (_ bv128 8) (_ bv0 8))", 8, 128ULL}, // w8/bvsmod/128/0
    {"(bvshl (_ bv0 8) (_ bv0 8))", 8, 0ULL}, // w8/bvshl/0/0
    {"(bvshl (_ bv0 8) (_ bv7 8))", 8, 0ULL}, // w8/bvshl/0/7
    {"(bvshl (_ bv0 8) (_ bv8 8))", 8, 0ULL}, // w8/bvshl/0/8
    {"(bvshl (_ bv0 8) (_ bv9 8))", 8, 0ULL}, // w8/bvshl/0/9
    {"(bvshl (_ bv0 8) (_ bv255 8))", 8, 0ULL}, // w8/bvshl/0/255
    {"(bvlshr (_ bv0 8) (_ bv0 8))", 8, 0ULL}, // w8/bvlshr/0/0
    {"(bvlshr (_ bv0 8) (_ bv7 8))", 8, 0ULL}, // w8/bvlshr/0/7
    {"(bvlshr (_ bv0 8) (_ bv8 8))", 8, 0ULL}, // w8/bvlshr/0/8
    {"(bvlshr (_ bv0 8) (_ bv9 8))", 8, 0ULL}, // w8/bvlshr/0/9
    {"(bvlshr (_ bv0 8) (_ bv255 8))", 8, 0ULL}, // w8/bvlshr/0/255
    {"(bvashr (_ bv0 8) (_ bv0 8))", 8, 0ULL}, // w8/bvashr/0/0
    {"(bvashr (_ bv0 8) (_ bv7 8))", 8, 0ULL}, // w8/bvashr/0/7
    {"(bvashr (_ bv0 8) (_ bv8 8))", 8, 0ULL}, // w8/bvashr/0/8
    {"(bvashr (_ bv0 8) (_ bv9 8))", 8, 0ULL}, // w8/bvashr/0/9
    {"(bvashr (_ bv0 8) (_ bv255 8))", 8, 0ULL}, // w8/bvashr/0/255
    {"((_ rotate_left 0) (_ bv128 8))", 8, 128ULL}, // w8/rotl/0/128
    {"((_ rotate_left 7) (_ bv128 8))", 8, 64ULL}, // w8/rotl/7/128
    {"((_ rotate_left 8) (_ bv128 8))", 8, 128ULL}, // w8/rotl/8/128
    {"((_ rotate_left 9) (_ bv128 8))", 8, 1ULL}, // w8/rotl/9/128
    {"((_ rotate_left 16) (_ bv128 8))", 8, 128ULL}, // w8/rotl/16/128
    {"((_ rotate_left 1000) (_ bv128 8))", 8, 128ULL}, // w8/rotl/1000/128
    {"((_ rotate_right 0) (_ bv128 8))", 8, 128ULL}, // w8/rotr/0/128
    {"((_ rotate_right 7) (_ bv128 8))", 8, 1ULL}, // w8/rotr/7/128
    {"((_ rotate_right 8) (_ bv128 8))", 8, 128ULL}, // w8/rotr/8/128
    {"((_ rotate_right 9) (_ bv128 8))", 8, 64ULL}, // w8/rotr/9/128
    {"((_ rotate_right 16) (_ bv128 8))", 8, 128ULL}, // w8/rotr/16/128
    {"((_ rotate_right 1000) (_ bv128 8))", 8, 128ULL}, // w8/rotr/1000/128
    {"((_ extract 0 0) (_ bv128 8))", 1, 0ULL}, // w8/extract/0/0/128
    {"((_ extract 7 7) (_ bv128 8))", 1, 1ULL}, // w8/extract/7/7/128
    {"((_ extract 7 0) (_ bv128 8))", 8, 128ULL}, // w8/extract/7/0/128
    {"((_ extract 6 1) (_ bv128 8))", 6, 0ULL}, // w8/extract/6/1/128
    {"((_ zero_extend 0) (_ bv128 8))", 8, 128ULL}, // w8/zext/0/128
    {"((_ sign_extend 0) (_ bv128 8))", 8, 128ULL}, // w8/sext/0/128
    {"((_ zero_extend 1) (_ bv128 8))", 9, 128ULL}, // w8/zext/1/128
    {"((_ sign_extend 1) (_ bv128 8))", 9, 384ULL}, // w8/sext/1/128
    {"((_ zero_extend 55) (_ bv128 8))", 63, 128ULL}, // w8/zext/55/128
    {"((_ sign_extend 55) (_ bv128 8))", 63, 9223372036854775680ULL}, // w8/sext/55/128
    {"((_ zero_extend 56) (_ bv128 8))", 64, 128ULL}, // w8/zext/56/128
    {"((_ sign_extend 56) (_ bv128 8))", 64, 18446744073709551488ULL}, // w8/sext/56/128
    {"((_ repeat 1) (_ bv128 8))", 8, 128ULL}, // w8/repeat/1/128
    {"((_ repeat 8) (_ bv128 8))", 64, 9259542123273814144ULL}, // w8/repeat/8/128
    {"(concat (_ bv128 8) (_ bv255 8))", 16, 33023ULL}, // w8/concat/128/255
    {"(bvnot (_ bv128 8))", 8, 127ULL}, // w8/bvnot/128
    {"(bvneg (_ bv128 8))", 8, 128ULL}, // w8/bvneg/128
    {"(= (_ bv128 8) (_ bv255 8))", 0, 0ULL}, // w8/eq/128/255
    {"(distinct (_ bv128 8) (_ bv255 8))", 0, 1ULL}, // w8/distinct/128/255
    {"(ite true (_ bv128 8) (_ bv255 8))", 8, 128ULL}, // w8/ite-true/128/255
    {"(ite false (_ bv128 8) (_ bv255 8))", 8, 255ULL}, // w8/ite-false/128/255
    {"(ite (bvult (_ bv128 8) (_ bv255 8)) (_ bv128 8) (_ bv255 8))", 8, 128ULL}, // w8/ite-cmp/128/255
    {"(not (bvult (_ bv128 8) (_ bv128 8)))", 0, 1ULL}, // w8/not/128
    {"(and (bvule (_ bv128 8) (_ bv128 8)) (bvuge (_ bv128 8) (_ bv128 8)))", 0, 1ULL}, // w8/and/128
    {"(or (bvugt (_ bv128 8) (_ bv128 8)) (bvslt (_ bv128 8) (_ bv128 8)))", 0, 0ULL}, // w8/or/128
    {"(xor (bvult (_ bv128 8) (_ bv128 8)) (bvslt (_ bv128 8) (_ bv128 8)))", 0, 0ULL}, // w8/xor/128
    {"(=> (bvult (_ bv128 8) (_ bv128 8)) (bvslt (_ bv128 8) (_ bv128 8)))", 0, 1ULL}, // w8/implies/128
    {"(bvadd (_ bv32768 16) (_ bv65535 16))", 16, 32767ULL}, // w16/bvadd/32768/65535
    {"(bvsub (_ bv32768 16) (_ bv65535 16))", 16, 32769ULL}, // w16/bvsub/32768/65535
    {"(bvmul (_ bv32768 16) (_ bv65535 16))", 16, 32768ULL}, // w16/bvmul/32768/65535
    {"(bvand (_ bv32768 16) (_ bv65535 16))", 16, 32768ULL}, // w16/bvand/32768/65535
    {"(bvor (_ bv32768 16) (_ bv65535 16))", 16, 65535ULL}, // w16/bvor/32768/65535
    {"(bvxor (_ bv32768 16) (_ bv65535 16))", 16, 32767ULL}, // w16/bvxor/32768/65535
    {"(bvshl (_ bv32768 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvshl/32768/65535
    {"(bvlshr (_ bv32768 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvlshr/32768/65535
    {"(bvashr (_ bv32768 16) (_ bv65535 16))", 16, 65535ULL}, // w16/bvashr/32768/65535
    {"(bvudiv (_ bv32768 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvudiv/32768/65535
    {"(bvurem (_ bv32768 16) (_ bv65535 16))", 16, 32768ULL}, // w16/bvurem/32768/65535
    {"(bvsdiv (_ bv32768 16) (_ bv65535 16))", 16, 32768ULL}, // w16/bvsdiv/32768/65535
    {"(bvsrem (_ bv32768 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvsrem/32768/65535
    {"(bvsmod (_ bv32768 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvsmod/32768/65535
    {"(bvcomp (_ bv32768 16) (_ bv65535 16))", 1, 0ULL}, // w16/bvcomp/32768/65535
    {"(bvult (_ bv32768 16) (_ bv65535 16))", 0, 1ULL}, // w16/bvult/32768/65535
    {"(bvule (_ bv32768 16) (_ bv65535 16))", 0, 1ULL}, // w16/bvule/32768/65535
    {"(bvugt (_ bv32768 16) (_ bv65535 16))", 0, 0ULL}, // w16/bvugt/32768/65535
    {"(bvuge (_ bv32768 16) (_ bv65535 16))", 0, 0ULL}, // w16/bvuge/32768/65535
    {"(bvslt (_ bv32768 16) (_ bv65535 16))", 0, 1ULL}, // w16/bvslt/32768/65535
    {"(bvsle (_ bv32768 16) (_ bv65535 16))", 0, 1ULL}, // w16/bvsle/32768/65535
    {"(bvsgt (_ bv32768 16) (_ bv65535 16))", 0, 0ULL}, // w16/bvsgt/32768/65535
    {"(bvsge (_ bv32768 16) (_ bv65535 16))", 0, 0ULL}, // w16/bvsge/32768/65535
    {"(bvudiv (_ bv32768 16) (_ bv0 16))", 16, 65535ULL}, // w16/bvudiv/32768/0
    {"(bvurem (_ bv32768 16) (_ bv0 16))", 16, 32768ULL}, // w16/bvurem/32768/0
    {"(bvsdiv (_ bv32768 16) (_ bv0 16))", 16, 1ULL}, // w16/bvsdiv/32768/0
    {"(bvsrem (_ bv32768 16) (_ bv0 16))", 16, 32768ULL}, // w16/bvsrem/32768/0
    {"(bvsmod (_ bv32768 16) (_ bv0 16))", 16, 32768ULL}, // w16/bvsmod/32768/0
    {"(bvshl (_ bv0 16) (_ bv0 16))", 16, 0ULL}, // w16/bvshl/0/0
    {"(bvshl (_ bv0 16) (_ bv15 16))", 16, 0ULL}, // w16/bvshl/0/15
    {"(bvshl (_ bv0 16) (_ bv16 16))", 16, 0ULL}, // w16/bvshl/0/16
    {"(bvshl (_ bv0 16) (_ bv17 16))", 16, 0ULL}, // w16/bvshl/0/17
    {"(bvshl (_ bv0 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvshl/0/65535
    {"(bvlshr (_ bv0 16) (_ bv0 16))", 16, 0ULL}, // w16/bvlshr/0/0
    {"(bvlshr (_ bv0 16) (_ bv15 16))", 16, 0ULL}, // w16/bvlshr/0/15
    {"(bvlshr (_ bv0 16) (_ bv16 16))", 16, 0ULL}, // w16/bvlshr/0/16
    {"(bvlshr (_ bv0 16) (_ bv17 16))", 16, 0ULL}, // w16/bvlshr/0/17
    {"(bvlshr (_ bv0 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvlshr/0/65535
    {"(bvashr (_ bv0 16) (_ bv0 16))", 16, 0ULL}, // w16/bvashr/0/0
    {"(bvashr (_ bv0 16) (_ bv15 16))", 16, 0ULL}, // w16/bvashr/0/15
    {"(bvashr (_ bv0 16) (_ bv16 16))", 16, 0ULL}, // w16/bvashr/0/16
    {"(bvashr (_ bv0 16) (_ bv17 16))", 16, 0ULL}, // w16/bvashr/0/17
    {"(bvashr (_ bv0 16) (_ bv65535 16))", 16, 0ULL}, // w16/bvashr/0/65535
    {"((_ rotate_left 0) (_ bv32768 16))", 16, 32768ULL}, // w16/rotl/0/32768
    {"((_ rotate_left 15) (_ bv32768 16))", 16, 16384ULL}, // w16/rotl/15/32768
    {"((_ rotate_left 16) (_ bv32768 16))", 16, 32768ULL}, // w16/rotl/16/32768
    {"((_ rotate_left 17) (_ bv32768 16))", 16, 1ULL}, // w16/rotl/17/32768
    {"((_ rotate_left 32) (_ bv32768 16))", 16, 32768ULL}, // w16/rotl/32/32768
    {"((_ rotate_left 1000) (_ bv32768 16))", 16, 128ULL}, // w16/rotl/1000/32768
    {"((_ rotate_right 0) (_ bv32768 16))", 16, 32768ULL}, // w16/rotr/0/32768
    {"((_ rotate_right 15) (_ bv32768 16))", 16, 1ULL}, // w16/rotr/15/32768
    {"((_ rotate_right 16) (_ bv32768 16))", 16, 32768ULL}, // w16/rotr/16/32768
    {"((_ rotate_right 17) (_ bv32768 16))", 16, 16384ULL}, // w16/rotr/17/32768
    {"((_ rotate_right 32) (_ bv32768 16))", 16, 32768ULL}, // w16/rotr/32/32768
    {"((_ rotate_right 1000) (_ bv32768 16))", 16, 128ULL}, // w16/rotr/1000/32768
    {"((_ extract 0 0) (_ bv32768 16))", 1, 0ULL}, // w16/extract/0/0/32768
    {"((_ extract 15 15) (_ bv32768 16))", 1, 1ULL}, // w16/extract/15/15/32768
    {"((_ extract 15 0) (_ bv32768 16))", 16, 32768ULL}, // w16/extract/15/0/32768
    {"((_ extract 14 1) (_ bv32768 16))", 14, 0ULL}, // w16/extract/14/1/32768
    {"((_ zero_extend 0) (_ bv32768 16))", 16, 32768ULL}, // w16/zext/0/32768
    {"((_ sign_extend 0) (_ bv32768 16))", 16, 32768ULL}, // w16/sext/0/32768
    {"((_ zero_extend 1) (_ bv32768 16))", 17, 32768ULL}, // w16/zext/1/32768
    {"((_ sign_extend 1) (_ bv32768 16))", 17, 98304ULL}, // w16/sext/1/32768
    {"((_ zero_extend 47) (_ bv32768 16))", 63, 32768ULL}, // w16/zext/47/32768
    {"((_ sign_extend 47) (_ bv32768 16))", 63, 9223372036854743040ULL}, // w16/sext/47/32768
    {"((_ zero_extend 48) (_ bv32768 16))", 64, 32768ULL}, // w16/zext/48/32768
    {"((_ sign_extend 48) (_ bv32768 16))", 64, 18446744073709518848ULL}, // w16/sext/48/32768
    {"((_ repeat 1) (_ bv32768 16))", 16, 32768ULL}, // w16/repeat/1/32768
    {"((_ repeat 4) (_ bv32768 16))", 64, 9223512776490647552ULL}, // w16/repeat/4/32768
    {"(concat (_ bv32768 16) (_ bv65535 16))", 32, 2147549183ULL}, // w16/concat/32768/65535
    {"(bvnot (_ bv32768 16))", 16, 32767ULL}, // w16/bvnot/32768
    {"(bvneg (_ bv32768 16))", 16, 32768ULL}, // w16/bvneg/32768
    {"(= (_ bv32768 16) (_ bv65535 16))", 0, 0ULL}, // w16/eq/32768/65535
    {"(distinct (_ bv32768 16) (_ bv65535 16))", 0, 1ULL}, // w16/distinct/32768/65535
    {"(ite true (_ bv32768 16) (_ bv65535 16))", 16, 32768ULL}, // w16/ite-true/32768/65535
    {"(ite false (_ bv32768 16) (_ bv65535 16))", 16, 65535ULL}, // w16/ite-false/32768/65535
    {"(ite (bvult (_ bv32768 16) (_ bv65535 16)) (_ bv32768 16) (_ bv65535 16))", 16, 32768ULL}, // w16/ite-cmp/32768/65535
    {"(not (bvult (_ bv32768 16) (_ bv32768 16)))", 0, 1ULL}, // w16/not/32768
    {"(and (bvule (_ bv32768 16) (_ bv32768 16)) (bvuge (_ bv32768 16) (_ bv32768 16)))", 0, 1ULL}, // w16/and/32768
    {"(or (bvugt (_ bv32768 16) (_ bv32768 16)) (bvslt (_ bv32768 16) (_ bv32768 16)))", 0, 0ULL}, // w16/or/32768
    {"(xor (bvult (_ bv32768 16) (_ bv32768 16)) (bvslt (_ bv32768 16) (_ bv32768 16)))", 0, 0ULL}, // w16/xor/32768
    {"(=> (bvult (_ bv32768 16) (_ bv32768 16)) (bvslt (_ bv32768 16) (_ bv32768 16)))", 0, 1ULL}, // w16/implies/32768
    {"(bvadd (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775807ULL}, // w64/bvadd/9223372036854775808/18446744073709551615
    {"(bvsub (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775809ULL}, // w64/bvsub/9223372036854775808/18446744073709551615
    {"(bvmul (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775808ULL}, // w64/bvmul/9223372036854775808/18446744073709551615
    {"(bvand (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775808ULL}, // w64/bvand/9223372036854775808/18446744073709551615
    {"(bvor (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 18446744073709551615ULL}, // w64/bvor/9223372036854775808/18446744073709551615
    {"(bvxor (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775807ULL}, // w64/bvxor/9223372036854775808/18446744073709551615
    {"(bvshl (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvshl/9223372036854775808/18446744073709551615
    {"(bvlshr (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvlshr/9223372036854775808/18446744073709551615
    {"(bvashr (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 18446744073709551615ULL}, // w64/bvashr/9223372036854775808/18446744073709551615
    {"(bvudiv (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvudiv/9223372036854775808/18446744073709551615
    {"(bvurem (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775808ULL}, // w64/bvurem/9223372036854775808/18446744073709551615
    {"(bvsdiv (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775808ULL}, // w64/bvsdiv/9223372036854775808/18446744073709551615
    {"(bvsrem (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvsrem/9223372036854775808/18446744073709551615
    {"(bvsmod (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvsmod/9223372036854775808/18446744073709551615
    {"(bvcomp (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 1, 0ULL}, // w64/bvcomp/9223372036854775808/18446744073709551615
    {"(bvult (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 1ULL}, // w64/bvult/9223372036854775808/18446744073709551615
    {"(bvule (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 1ULL}, // w64/bvule/9223372036854775808/18446744073709551615
    {"(bvugt (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 0ULL}, // w64/bvugt/9223372036854775808/18446744073709551615
    {"(bvuge (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 0ULL}, // w64/bvuge/9223372036854775808/18446744073709551615
    {"(bvslt (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 1ULL}, // w64/bvslt/9223372036854775808/18446744073709551615
    {"(bvsle (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 1ULL}, // w64/bvsle/9223372036854775808/18446744073709551615
    {"(bvsgt (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 0ULL}, // w64/bvsgt/9223372036854775808/18446744073709551615
    {"(bvsge (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 0ULL}, // w64/bvsge/9223372036854775808/18446744073709551615
    {"(bvudiv (_ bv9223372036854775808 64) (_ bv0 64))", 64, 18446744073709551615ULL}, // w64/bvudiv/9223372036854775808/0
    {"(bvurem (_ bv9223372036854775808 64) (_ bv0 64))", 64, 9223372036854775808ULL}, // w64/bvurem/9223372036854775808/0
    {"(bvsdiv (_ bv9223372036854775808 64) (_ bv0 64))", 64, 1ULL}, // w64/bvsdiv/9223372036854775808/0
    {"(bvsrem (_ bv9223372036854775808 64) (_ bv0 64))", 64, 9223372036854775808ULL}, // w64/bvsrem/9223372036854775808/0
    {"(bvsmod (_ bv9223372036854775808 64) (_ bv0 64))", 64, 9223372036854775808ULL}, // w64/bvsmod/9223372036854775808/0
    {"(bvshl (_ bv0 64) (_ bv0 64))", 64, 0ULL}, // w64/bvshl/0/0
    {"(bvshl (_ bv0 64) (_ bv63 64))", 64, 0ULL}, // w64/bvshl/0/63
    {"(bvshl (_ bv0 64) (_ bv64 64))", 64, 0ULL}, // w64/bvshl/0/64
    {"(bvshl (_ bv0 64) (_ bv65 64))", 64, 0ULL}, // w64/bvshl/0/65
    {"(bvshl (_ bv0 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvshl/0/18446744073709551615
    {"(bvlshr (_ bv0 64) (_ bv0 64))", 64, 0ULL}, // w64/bvlshr/0/0
    {"(bvlshr (_ bv0 64) (_ bv63 64))", 64, 0ULL}, // w64/bvlshr/0/63
    {"(bvlshr (_ bv0 64) (_ bv64 64))", 64, 0ULL}, // w64/bvlshr/0/64
    {"(bvlshr (_ bv0 64) (_ bv65 64))", 64, 0ULL}, // w64/bvlshr/0/65
    {"(bvlshr (_ bv0 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvlshr/0/18446744073709551615
    {"(bvashr (_ bv0 64) (_ bv0 64))", 64, 0ULL}, // w64/bvashr/0/0
    {"(bvashr (_ bv0 64) (_ bv63 64))", 64, 0ULL}, // w64/bvashr/0/63
    {"(bvashr (_ bv0 64) (_ bv64 64))", 64, 0ULL}, // w64/bvashr/0/64
    {"(bvashr (_ bv0 64) (_ bv65 64))", 64, 0ULL}, // w64/bvashr/0/65
    {"(bvashr (_ bv0 64) (_ bv18446744073709551615 64))", 64, 0ULL}, // w64/bvashr/0/18446744073709551615
    {"((_ rotate_left 0) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/rotl/0/9223372036854775808
    {"((_ rotate_left 63) (_ bv9223372036854775808 64))", 64, 4611686018427387904ULL}, // w64/rotl/63/9223372036854775808
    {"((_ rotate_left 64) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/rotl/64/9223372036854775808
    {"((_ rotate_left 65) (_ bv9223372036854775808 64))", 64, 1ULL}, // w64/rotl/65/9223372036854775808
    {"((_ rotate_left 128) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/rotl/128/9223372036854775808
    {"((_ rotate_left 1000) (_ bv9223372036854775808 64))", 64, 549755813888ULL}, // w64/rotl/1000/9223372036854775808
    {"((_ rotate_right 0) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/rotr/0/9223372036854775808
    {"((_ rotate_right 63) (_ bv9223372036854775808 64))", 64, 1ULL}, // w64/rotr/63/9223372036854775808
    {"((_ rotate_right 64) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/rotr/64/9223372036854775808
    {"((_ rotate_right 65) (_ bv9223372036854775808 64))", 64, 4611686018427387904ULL}, // w64/rotr/65/9223372036854775808
    {"((_ rotate_right 128) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/rotr/128/9223372036854775808
    {"((_ rotate_right 1000) (_ bv9223372036854775808 64))", 64, 8388608ULL}, // w64/rotr/1000/9223372036854775808
    {"((_ extract 0 0) (_ bv9223372036854775808 64))", 1, 0ULL}, // w64/extract/0/0/9223372036854775808
    {"((_ extract 63 63) (_ bv9223372036854775808 64))", 1, 1ULL}, // w64/extract/63/63/9223372036854775808
    {"((_ extract 63 0) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/extract/63/0/9223372036854775808
    {"((_ extract 62 1) (_ bv9223372036854775808 64))", 62, 0ULL}, // w64/extract/62/1/9223372036854775808
    {"((_ zero_extend 0) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/zext/0/9223372036854775808
    {"((_ sign_extend 0) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/sext/0/9223372036854775808
    {"((_ repeat 1) (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/repeat/1/9223372036854775808
    {"(bvnot (_ bv9223372036854775808 64))", 64, 9223372036854775807ULL}, // w64/bvnot/9223372036854775808
    {"(bvneg (_ bv9223372036854775808 64))", 64, 9223372036854775808ULL}, // w64/bvneg/9223372036854775808
    {"(= (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 0ULL}, // w64/eq/9223372036854775808/18446744073709551615
    {"(distinct (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 0, 1ULL}, // w64/distinct/9223372036854775808/18446744073709551615
    {"(ite true (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775808ULL}, // w64/ite-true/9223372036854775808/18446744073709551615
    {"(ite false (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 18446744073709551615ULL}, // w64/ite-false/9223372036854775808/18446744073709551615
    {"(ite (bvult (_ bv9223372036854775808 64) (_ bv18446744073709551615 64)) (_ bv9223372036854775808 64) (_ bv18446744073709551615 64))", 64, 9223372036854775808ULL}, // w64/ite-cmp/9223372036854775808/18446744073709551615
    {"(not (bvult (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)))", 0, 1ULL}, // w64/not/9223372036854775808
    {"(and (bvule (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)) (bvuge (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)))", 0, 1ULL}, // w64/and/9223372036854775808
    {"(or (bvugt (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)) (bvslt (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)))", 0, 0ULL}, // w64/or/9223372036854775808
    {"(xor (bvult (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)) (bvslt (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)))", 0, 0ULL}, // w64/xor/9223372036854775808
    {"(=> (bvult (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)) (bvslt (_ bv9223372036854775808 64) (_ bv9223372036854775808 64)))", 0, 1ULL}, // w64/implies/9223372036854775808
};

void z3_differential_values() {
    for (const auto& entry : ground_cases) {
        const auto term = parse(entry.text).front();
        assert(bv_solver::width(term, {}) == entry.width);
        assert(bv_solver::value(term, {}, {}) == entry.value);
    }
}

// SMT-LIB 2.6: (_ bvN w) denotes N mod 2^w. #b and #x literals keep their
// exact digit-count width; only the decimal indexed form wraps.
void indexed_literal_wrap() {
    const std::string leading = "(_ bv" + std::string(100, '0') + "21 4)";
    const std::string huge = "(_ bv" + std::string(300, '9') + " 4)";
    struct Literal { const char* text; unsigned width; std::uint64_t value; };
    const Literal cases[] = {
        {"(_ bv21 4)", 4, 5}, {"(_ bv00021 4)", 4, 5},
        {leading.c_str(), 4, 5}, {huge.c_str(), 4, 15},
        {"(_ bv0 1)", 1, 0}, {"(_ bv1 1)", 1, 1},
        {"(_ bv2 1)", 1, 0}, {"(_ bv3 1)", 1, 1},
        {"(_ bv8 3)", 3, 0}, {"(_ bv16 4)", 4, 0}, {"(_ bv17 4)", 4, 1},
        {"(_ bv18446744073709551616 64)", 64, 0},
        {"(_ bv18446744073709551617 64)", 64, 1},
        {"(_ bv340282366920938463463374607431768211457 64)", 64, 1}
    };
    for (const auto& entry : cases) {
        const auto term = parse(entry.text).front();
        assert(bv_solver::width(term, {}) == entry.width);
        assert(bv_solver::value(term, {}, {}) == entry.value);
        assert(bv_solver::value_wide(term, {}, {}) == Integer(std::to_string(entry.value)));
    }
    assert(bv_solver::check({}, parse("(= (_ bv21 4) #b0101)")).status == CheckResult::sat);
    assert(bv_solver::check({}, parse("(= (_ bv21 4) #b0100)")).status == CheckResult::unsat);
    const bv_solver::Environment env{{"x", 4}};
    const auto terms = parse("(= x (_ bv21 4))");
    const auto model = bv_solver::check(env, terms);
    assert(model.status == CheckResult::sat && model.model.at("x") == 5);
    assert(bv_solver::value(terms[0], env, model.model) == 1);

    const std::string wide = "(_ bv340282366920938463463374607431768211457 128)";
    assert(bv_solver::width_wide(parse(wide)[0], {}) == 128);
    assert(bv_solver::value_wide(parse(wide)[0], {}, {}) == Integer(1));
    assert(bv_solver::value_wide(parse("(_ bv" + std::string(100, '0') + "1 128)")[0], {}, {}) == Integer(1));
    assert(bv_solver::check_wide({}, parse("(= " + wide + " (_ bv1 128))")).status == CheckResult::sat);
    assert(bv_solver::check_wide({}, parse("(distinct " + wide + " (_ bv1 128))")).status == CheckResult::unsat);
    const std::string wide_huge = "(_ bv" + std::string(300, '9') + " 128)";
    assert(bv_solver::width_wide(parse(wide_huge)[0], {}) == 128);
    assert(bv_solver::value_wide(parse(wide_huge)[0], {}, {})
           == (Integer(1) << 128) - Integer(1));

    // Exact binary/hexadecimal widths are unchanged by the decimal rule.
    assert(bv_solver::width(parse("#b0000")[0], {}) == 4);
    assert(bv_solver::width(parse("#x00")[0], {}) == 8);
    assert(bv_solver::value(parse("(= #b0000 (_ bv0 4))")[0], {}, {}) == 1);
    assert(error_category([] { (void)bv_solver::width(parse("(= #b0 #b00)")[0], {}); })
           == ErrorCategory::semantic);
    const std::string binary = "#b" + std::string(65, '1');
    const std::string hexadecimal = "#x" + std::string(17, '0');
    assert(error_category([&] { (void)bv_solver::width(parse(binary)[0], {}); })
           == ErrorCategory::unsupported);
    assert(error_category([&] { (void)bv_solver::width(parse(hexadecimal)[0], {}); })
           == ErrorCategory::unsupported);
    assert(error_category([] { (void)bv_solver::width(parse("(_ bv0 65)")[0], {}); })
           == ErrorCategory::unsupported);
    const std::string wide_binary = "#b" + std::string(129, '1');
    const std::string wide_hexadecimal = "#x" + std::string(33, '0');
    assert(error_category([&] { (void)bv_solver::width_wide(parse(wide_binary)[0], {}); })
           == ErrorCategory::unsupported);
    assert(error_category([&] { (void)bv_solver::width_wide(parse(wide_hexadecimal)[0], {}); })
           == ErrorCategory::unsupported);
}

// bvcomp is a width-1 BV result, not a Bool result. The QF_BV tape admits only
// Bool and BitVec sorts; bv2nat returns Int and (_ int2bv w) takes Int, so
// both stay unsupported instead of composing with the separate QF_LIA fragment.
void bvcomp_resolution() {
    assert(bv_solver::builtin("bvcomp"));
    assert(!bv_solver::builtin("bv2nat") && !bv_solver::builtin("int2bv"));
    assert(bv_solver::width(parse("(bvcomp #b0001 #b0001)")[0], {}) == 1);
    assert(bv_solver::value(parse("(bvcomp #b0001 #b0001)")[0], {}, {}) == 1);
    assert(bv_solver::value(parse("(bvcomp #b0001 #b0000)")[0], {}, {}) == 0);
    assert(bv_solver::value(parse("(= (bvcomp #b1 #b1) #b1)")[0], {}, {}) == 1);
    for (const char* text : {"(bvcomp #b0 #b00)", "(bvcomp true false)",
                             "(bvcomp #b1)", "(bvcomp #b1 #b1 #b1)"}) {
        const auto term = parse(text).front();
        assert(error_category([&] { (void)bv_solver::width(term, {}); }) == ErrorCategory::semantic);
    }
    assert(error_category([] { (void)bv_solver::width(parse("(bv2nat #b0)")[0], {}); })
           == ErrorCategory::unsupported);
    assert(error_category([] { (void)bv_solver::width(parse("((_ int2bv 4) 1)")[0], {}); })
           == ErrorCategory::unsupported);
    assert(bv_solver::check({}, parse("(= (bvcomp #b1 #b1) #b1)")).status == CheckResult::sat);
    assert(bv_solver::check({}, parse("(= (bvcomp #b1 #b1) #b0)")).status == CheckResult::unsat);
    const bv_solver::Environment env{{"x", 4}, {"y", 4}};
    const auto same = bv_solver::check(env, parse("(= (bvcomp x y) #b1)"));
    assert(same.status == CheckResult::sat && same.model.at("x") == same.model.at("y"));
    const auto different = bv_solver::check(env, parse("(= (bvcomp x y) #b0)"));
    assert(different.status == CheckResult::sat && different.model.at("x") != different.model.at("y"));
    assert(bv_solver::check(env, parse("(= (bvcomp x x) #b0)")).status == CheckResult::unsat);
    const auto certified = bv_solver::check_certified({{"x", 1}, {"y", 1}},
        parse("(= x y) (distinct (bvcomp x y) #b1)"), 16);
    assert(certified.result.status == CheckResult::unsat && certified.certificate);
    const bv_solver::Environment wide{{"x", 65}, {"y", 65}};
    const auto comparison = parse("(bvcomp x y)")[0];
    assert(bv_solver::value_wide(comparison, wide, {{"x", Integer(7)}, {"y", Integer(7)}}) == Integer(1));
    assert(bv_solver::value_wide(comparison, wide, {{"x", Integer(7)}, {"y", Integer(8)}}) == Integer(0));
    assert(bv_solver::check_wide(wide, parse("(= (bvcomp x x) #b1)")).status == CheckResult::sat);
}

// Same z3-derived boundaries, but with 17-bit variables pinned by assertions
// so the bit-blasted search path (not just `value`) must agree.
struct BlastCase {
    const char* text; std::uint64_t x, y; unsigned width; std::uint64_t value;
};
const BlastCase blast_cases[] = {
    {"(bvcomp x y)", 131071, 131071, 1, 1ULL}, // comp_eq
    {"(bvcomp x y)", 131071, 131070, 1, 0ULL}, // comp_ne
    {"(bvudiv x y)", 65536, 0, 17, 131071ULL}, // udiv0
    {"(bvurem x y)", 65536, 0, 17, 65536ULL}, // urem0
    {"(bvsdiv x y)", 65536, 0, 17, 1ULL}, // sdiv0
    {"(bvsrem x y)", 65536, 0, 17, 65536ULL}, // srem0
    {"(bvsmod x y)", 65536, 0, 17, 65536ULL}, // smod0
    {"(bvsdiv x y)", 65536, 131071, 17, 65536ULL}, // sdiv_ovf
    {"(bvsrem x y)", 65536, 131071, 17, 0ULL}, // srem_ovf
    {"(bvsmod x y)", 65536, 131071, 17, 0ULL}, // smod_ovf
    {"(bvshl x y)", 1, 16, 17, 65536ULL}, // shl_width_minus1
    {"(bvshl x y)", 1, 17, 17, 0ULL}, // shl_width
    {"(bvshl x y)", 1, 18, 17, 0ULL}, // shl_over
    {"(bvlshr x y)", 65536, 17, 17, 0ULL}, // lshr_width
    {"(bvashr x y)", 65536, 17, 17, 131071ULL}, // ashr_width
    {"(bvashr x y)", 65536, 18, 17, 131071ULL}, // ashr_over
    {"((_ rotate_left 17) x)", 3, 0, 17, 3ULL}, // rotl_width
    {"((_ rotate_left 1000) x)", 3, 0, 17, 49152ULL}, // rotl_big
    {"((_ rotate_right 1000) x)", 3, 0, 17, 24ULL}, // rotr_big
    {"((_ extract 16 0) x)", 131071, 0, 17, 131071ULL}, // extract_full
    {"((_ zero_extend 47) x)", 3, 0, 64, 3ULL}, // zext_max
    {"((_ sign_extend 47) x)", 65536, 0, 64, 18446744073709486080ULL}, // sext_max
    {"((_ repeat 3) x)", 3, 0, 51, 51540000771ULL}, // repeat_max
    {"(concat x y)", 3, 5, 34, 393221ULL}, // concat
    {"(ite (bvslt x y) x y)", 65536, 0, 17, 65536ULL}, // ite_signed
    {"(bvnot x)", 0, 0, 17, 131071ULL}, // bvnot
    {"(bvneg x)", 1, 0, 17, 131071ULL}, // bvneg
};

void bitblast_boundaries() {
    const bv_solver::Environment env{{"x", 17}, {"y", 17}};
    for (const auto& entry : blast_cases) {
        const std::string pin = "(= x " + decimal_literal_text(entry.x, 17)
                              + ") (= y " + decimal_literal_text(entry.y, 17) + ") ";
        const std::string expected = decimal_literal_text(entry.value, entry.width);
        const auto assertions = parse(pin + "(= " + entry.text + " " + expected + ")");
        const auto positive = bv_solver::check(env, assertions, 64);
        assert(positive.status == CheckResult::sat);
        for (const auto& term : assertions)
            assert(bv_solver::value(term, env, positive.model) == 1);
        const auto negative = bv_solver::check(env,
            parse(pin + "(distinct " + entry.text + " " + expected + ")"), 64);
        assert(negative.status == CheckResult::unsat);
    }
}

// The 65-bit wide path exercises BitBlast::shift's high shift-amount bits and
// the multi-word bvcomp equality gate; the explicit work budget keeps these
// checks decidable rather than budget-exhausted `unknown`.
void wide_bitblast_boundaries() {
    struct Case {
        const char* text; Integer x, y; unsigned width; Integer value;
    };
    const Case cases[] = {
    {"(bvshl x y)", Integer(1), Integer(64), 65, Integer(1) << 64},
    {"(bvshl x y)", Integer(1), Integer(65), 65, Integer(0)},
    {"(bvshl x y)", Integer(1), Integer(128), 65, Integer(0)},
    {"(bvlshr x y)", Integer(1) << 64, Integer(64), 65, Integer(1)},
    {"(bvashr x y)", Integer(1) << 64, Integer(64), 65, (Integer(1) << 65) - Integer(1)},
    {"(bvashr x y)", Integer(1) << 64, Integer(65), 65, (Integer(1) << 65) - Integer(1)},
    {"(bvcomp x y)", (Integer(1) << 64) + Integer(1), (Integer(1) << 64) + Integer(1), 1, Integer(1)},
    {"(bvcomp x y)", (Integer(1) << 64) + Integer(1), (Integer(1) << 64) + Integer(2), 1, Integer(0)},
    };
    const bv_solver::Environment env{{"x", 65}, {"y", 65}};
    const auto lit = [](unsigned w, const Integer& v) { return bv_solver::literal_wide(w, v); };
    for (const auto& entry : cases) {
        const std::string pin = "(= x " + lit(65, entry.x)
                              + ") (= y " + lit(65, entry.y) + ") ";
        const std::string expected = lit(entry.width, entry.value);
        const auto assertions = parse(pin + "(= " + entry.text + " " + expected + ")");
        const auto positive = bv_solver::check_wide(env, assertions, 130, 100000000);
        assert(positive.status == CheckResult::sat);
        for (const auto& term : assertions)
            assert(bv_solver::value_wide(term, env, positive.model) == Integer(1));
        const auto negative = bv_solver::check_wide(env,
            parse(pin + "(distinct " + entry.text + " " + expected + ")"), 130, 100000000);
        assert(negative.status == CheckResult::unsat);
    }
}
int main() {
    exhaustive_small_widths();
    wide_values();
    validation();
    indexed_literal_wrap();
    bvcomp_resolution();
    z3_differential_values();
    bitblast_boundaries();
    wide_bitblast_boundaries();
}
