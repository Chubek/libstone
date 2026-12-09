// Arbitrary-width (>= 129-bit) bit-vectors in the additive extended bv_solver
// API (deviation D19). This test is self-contained: it includes only the public
// headers, uses BitVector as an INDEPENDENT concrete-value oracle, and never
// depends on Session, CMake, or any other test file.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/bv_solver.hpp>
#include <smtlib2/bitvector.hpp>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include <tuple>
#include <vector>

using smtlib2::BitVector;
using smtlib2::CheckResult;
using smtlib2::Error;
using smtlib2::ErrorCategory;
using smtlib2::Integer;
using smtlib2::parse;
namespace bv_solver = smtlib2::bv_solver;

template <class F>
ErrorCategory error_category(F f) {
    try { f(); } catch (const Error& e) { return e.category(); }
    assert(false && "expected a categorized Error");
    return ErrorCategory::unspecified;
}

// Build a `#b...` literal directly from an Integer's bits. This is deliberately
// independent of the solver's own literal formatter.
static std::string binlit(unsigned w, const Integer& v) {
    std::string s = "#b";
    for (unsigned i = w; i; --i) s += v.test_bit(i - 1) ? '1' : '0';
    return s;
}

// Independent oracle: compute a concrete fixed-size operation with BitVector
// (no term elaboration, no bit-blasting, no solver state).
static Integer oracle(unsigned w, const std::string& op,
                       const Integer& a, const Integer& b) {
    BitVector x(w, a), y(w, b);
    if (op == "bvadd")  return (x + y).unsigned_value();
    if (op == "bvsub")  return (x - y).unsigned_value();
    if (op == "bvmul")  return (x * y).unsigned_value();
    if (op == "bvand")  return (x & y).unsigned_value();
    if (op == "bvor")   return (x | y).unsigned_value();
    if (op == "bvxor")  return (x ^ y).unsigned_value();
    if (op == "bvshl")  return x.shl(y).unsigned_value();
    if (op == "bvlshr") return x.lshr(y).unsigned_value();
    if (op == "bvashr") return x.ashr(y).unsigned_value();
    if (op == "bvudiv") return x.udiv(y).unsigned_value();
    if (op == "bvurem") return x.urem(y).unsigned_value();
    if (op == "bvsdiv") return x.sdiv(y).unsigned_value();
    if (op == "bvsrem") return x.srem(y).unsigned_value();
    if (op == "bvsmod") return x.smod(y).unsigned_value();
    if (op == "bvult")  return Integer(x.unsigned_compare(y) <  0 ? 1 : 0);
    if (op == "bvule")  return Integer(x.unsigned_compare(y) <= 0 ? 1 : 0);
    if (op == "bvugt")  return Integer(x.unsigned_compare(y) >  0 ? 1 : 0);
    if (op == "bvuge")  return Integer(x.unsigned_compare(y) >= 0 ? 1 : 0);
    if (op == "bvslt")  return Integer(x.signed_compare(y) <  0 ? 1 : 0);
    if (op == "bvsle")  return Integer(x.signed_compare(y) <= 0 ? 1 : 0);
    if (op == "bvsgt")  return Integer(x.signed_compare(y) >  0 ? 1 : 0);
    if (op == "bvsge")  return Integer(x.signed_compare(y) >= 0 ? 1 : 0);
    assert(false && "unknown op");
    return Integer{};
}

// Evaluate a parsed binary term through the additive arbitrary-width API.
static Integer solve_bin(const std::string& op, unsigned w,
                         const Integer& a, const Integer& b) {
    const auto text = "(" + op + " " + binlit(w, a) + " " + binlit(w, b) + ")";
    const auto term = parse(text)[0];
    return bv_solver::value_arbitrary(term, {}, {});
}

// Many independent value checks at one width: arithmetic/bitwise/division,
// comparisons, division-by-zero, shifts (including amounts whose 2^k distance
// is >= 128, which specifically exercises the generalized barrel shifter),
// unary ops, and width-changing indexed operators.
static void value_battery(unsigned w) {
    const Integer a = (Integer(1) << (w - 1)) + Integer(0x1234);
    const Integer b = (Integer(1) << (w - 2)) + Integer(0x9ab);
    const char* binops[] = {
        "bvadd", "bvsub", "bvmul", "bvand", "bvor", "bvxor",
        "bvudiv", "bvurem", "bvsdiv", "bvsrem", "bvsmod",
        "bvult", "bvule", "bvugt", "bvuge", "bvslt", "bvsle", "bvsgt", "bvsge"
    };
    for (auto op : binops) assert(solve_bin(op, w, a, b) == oracle(w, op, a, b));

    const Integer c(0), d = (Integer(1) << (w - 1)) + Integer(1);
    for (auto op : binops) assert(solve_bin(op, w, c, d) == oracle(w, op, c, d));

    // Division / remainder at a zero divisor (FixedSizeBitVectors semantics).
    const char* divs[] = {"bvudiv", "bvurem", "bvsdiv", "bvsrem", "bvsmod"};
    for (auto op : divs)
        assert(solve_bin(op, w, a, Integer(0)) == oracle(w, op, a, Integer(0)));

    // Shifts: 0, small, 127, 128 (bit 7), w-1, w, and > w. The 128 amount at
    // widths > 128 distinguishes the arbitrary-width shifter from the old
    // `k >= 7` shortcut that zeroed the whole word.
    const Integer amounts[] = {
        Integer(0), Integer(1), Integer(5), Integer(63), Integer(127),
        Integer(128), Integer(w / 2), Integer(w - 1), Integer(w), Integer(w + 7)
    };
    const char* shifts[] = {"bvshl", "bvlshr", "bvashr"};
    for (const auto& amt : amounts)
        for (auto op : shifts)
            assert(solve_bin(op, w, a, amt) == oracle(w, op, a, amt));

    // Unary operations.
    assert(bv_solver::value_arbitrary(parse("(bvneg " + binlit(w, a) + ")")[0], {}, {})
           == (-BitVector(w, a)).unsigned_value());
    assert(bv_solver::value_arbitrary(parse("(bvnot " + binlit(w, a) + ")")[0], {}, {})
           == (~BitVector(w, a)).unsigned_value());

    // bvcomp is a width-1 BV result.
    assert(bv_solver::value_arbitrary(
               parse("(bvcomp " + binlit(w, a) + " " + binlit(w, a) + ")")[0], {}, {})
           == Integer(1));
    assert(bv_solver::value_arbitrary(
               parse("(bvcomp " + binlit(w, a) + " " + binlit(w, b) + ")")[0], {}, {})
           == Integer(0));

    // Width-changing operators, checked against direct BitVector oracles.
    {
        // concat (w + w = 2w bits)
        const Integer expected = BitVector(w, a).concat(BitVector(w, b)).unsigned_value();
        const auto term = parse("(concat " + binlit(w, a) + " " + binlit(w, b) + ")")[0];
        assert(bv_solver::value_arbitrary(term, {}, {}) == expected);
    }
    {
        // extract [w-1 : w/2]
        const Integer expected = BitVector(w, a).extract(w - 1, w / 2).unsigned_value();
        const auto term = parse("((_ extract " + std::to_string(w - 1) + " "
                                + std::to_string(w / 2) + ") " + binlit(w, a) + ")")[0];
        assert(bv_solver::value_arbitrary(term, {}, {}) == expected);
    }
    {
        // zero_extend / sign_extend by 5
        const auto tz = parse("((_ zero_extend 5) " + binlit(w, a) + ")")[0];
        assert(bv_solver::value_arbitrary(tz, {}, {}) == BitVector(w + 5, a).unsigned_value());
        const auto ts = parse("((_ sign_extend 5) " + binlit(w, a) + ")")[0];
        assert(bv_solver::value_arbitrary(ts, {}, {})
               == BitVector(w + 5, BitVector(w, a).signed_value()).unsigned_value());
    }
    {
        // rotate_left / rotate_right by 7 (oracle via shifts + or)
        const unsigned n = 7;
        const Integer rl = (BitVector(w, a).shl(BitVector(w, Integer(n)))
                            | BitVector(w, a).lshr(BitVector(w, Integer(w - n)))).unsigned_value();
        const Integer rr = (BitVector(w, a).lshr(BitVector(w, Integer(n)))
                            | BitVector(w, a).shl(BitVector(w, Integer(w - n)))).unsigned_value();
        const auto tl = parse("((_ rotate_left " + std::to_string(n) + ") " + binlit(w, a) + ")")[0];
        const auto tr = parse("((_ rotate_right " + std::to_string(n) + ") " + binlit(w, a) + ")")[0];
        assert(bv_solver::value_arbitrary(tl, {}, {}) == rl);
        assert(bv_solver::value_arbitrary(tr, {}, {}) == rr);
    }
    // Decimal literal modulo 2^w at arbitrary width.
    {
        const Integer big = (Integer(1) << (w + 3)) + Integer(0x7);
        const auto term = parse("(_ bv" + big.to_string() + " " + std::to_string(w) + ")")[0];
        assert(bv_solver::value_arbitrary(term, {}, {}) == BitVector(w, big).unsigned_value());
    }
}

// sat/unsat decisions and witness validation at one width. Witnesses are
// re-validated against every assertion through value_arbitrary (the source
// evaluator that delegates to BitVector), and one case is additionally
// cross-checked with a direct BitVector computation on the returned model.
static void sat_unsat_at(unsigned w, const bv_solver::WideLimits& lim) {
    const Integer a = (Integer(1) << (w - 1)) + Integer(0x1234);
    const Integer b = (Integer(1) << (w - 2)) + Integer(0x9ab);
    const std::string la = binlit(w, a), lb = binlit(w, b);
    const bv_solver::Environment env{{"x", w}, {"y", w}};

    // SAT: pinned variables; model equals constants; witnesses validate.
    {
        const auto as = parse("(= x " + la + ") (= y " + lb + ")");
        const auto r = bv_solver::check_arbitrary(env, as, lim);
        assert(r.status == CheckResult::sat);
        assert(r.model.at("x") == a);
        assert(r.model.at("y") == b);
        for (const auto& t : as)
            assert(bv_solver::value_arbitrary(t, env, r.model, lim) == Integer(1));
    }
    // SAT: x == y (multi-word equality gate).
    {
        const auto r = bv_solver::check_arbitrary(env, parse("(= x y)"), lim);
        assert(r.status == CheckResult::sat);
        assert(r.model.at("x") == r.model.at("y"));
    }
    // UNSAT: x equals two different constants.
    {
        const auto r = bv_solver::check_arbitrary(
            env, parse("(= x " + la + ") (= x " + lb + ")"), lim);
        assert(r.status == CheckResult::unsat);
    }
    // UNSAT: distinct of a constant with itself.
    {
        const auto r = bv_solver::check_arbitrary(
            env, parse("(distinct " + la + " " + la + ")"), lim);
        assert(r.status == CheckResult::unsat);
    }
    // SAT: bvadd with pinned operands + witness validation + independent oracle.
    {
        const Integer sum = (BitVector(w, a) + BitVector(w, b)).unsigned_value();
        const auto as = parse("(= x " + la + ") (= y " + lb + ") (= (bvadd x y) "
                             + binlit(w, sum) + ")");
        const auto r = bv_solver::check_arbitrary(env, as, lim);
        assert(r.status == CheckResult::sat);
        for (const auto& t : as)
            assert(bv_solver::value_arbitrary(t, env, r.model, lim) == Integer(1));
        assert((BitVector(w, r.model.at("x")) + BitVector(w, r.model.at("y"))).unsigned_value()
               == sum);
    }
    // UNSAT: pinned bvadd cannot equal a wrong value.
    {
        const Integer wrong = (BitVector(w, a) + BitVector(w, b)
                               + BitVector(w, Integer(1))).unsigned_value();
        const auto r = bv_solver::check_arbitrary(
            env, parse("(= x " + la + ") (= y " + lb + ") (= (bvadd x y) "
                       + binlit(w, wrong) + ")"), lim);
        assert(r.status == CheckResult::unsat);
    }
    // SAT: constant shift by 128 (bit 7 of the amount). Under the old
    // `k >= 7` shortcut this was zeroed and became UNSAT / unknown.
    {
        const Integer one(1), amt(128);
        const Integer shifted = BitVector(w, one).shl(BitVector(w, amt)).unsigned_value();
        const auto as = parse("(= x " + binlit(w, one) + ") (= (bvshl x "
                             + binlit(w, amt) + ") " + binlit(w, shifted) + ")");
        const auto r = bv_solver::check_arbitrary(env, as, lim);
        assert(r.status == CheckResult::sat);
        for (const auto& t : as)
            assert(bv_solver::value_arbitrary(t, env, r.model, lim) == Integer(1));
    }
    // UNSAT: x=1 shifted left by 128 cannot be zero (would be SAT under bug).
    {
        const Integer one(1), amt(128);
        const auto as = parse("(= x " + binlit(w, one) + ") (= (bvshl x "
                             + binlit(w, amt) + ") " + binlit(w, Integer(0)) + ")");
        const auto r = bv_solver::check_arbitrary(env, as, lim);
        assert(r.status == CheckResult::unsat);
    }
}

// Widths above the configured limit -> unsupported (never truncated); budget
// exhaustion -> unknown (never unsat).
static void limits_and_unknown() {
    const bv_solver::WideLimits small{200, 16384, 100000000};
    assert(error_category([&] {
               (void)bv_solver::check_arbitrary({{"x", 256}}, parse("(= x x)"), small);
           }) == ErrorCategory::unsupported);
    assert(error_category([&] {
               (void)bv_solver::width_arbitrary(parse("(_ bv1 256)")[0], {}, small);
           }) == ErrorCategory::unsupported);
    assert(error_category([&] {
               (void)bv_solver::literal_arbitrary(256, Integer(1), small);
           }) == ErrorCategory::unsupported);
    // A width just above the default max_width (4096) is unsupported too.
    assert(error_category([&] {
               (void)bv_solver::check_arbitrary({{"x", 4097}}, parse("(= x x)"));
           }) == ErrorCategory::unsupported);

    // Exhausted max_bits is inconclusive, not UNSAT.
    {
        const bv_solver::WideLimits tiny{4096, 10, 100000000};
        const auto r = bv_solver::check_arbitrary(
            {{"x", 256}}, parse("(= x (_ bv1 256))"), tiny);
        assert(r.status == CheckResult::unknown);
        assert(r.status != CheckResult::unsat);
    }
    // Exhausted max_work is inconclusive, not UNSAT.
    {
        const bv_solver::WideLimits starved{4096, 16384, 1};
        const auto r = bv_solver::check_arbitrary(
            {{"x", 256}}, parse("(= x x)"), starved);
        assert(r.status == CheckResult::unknown);
        assert(r.status != CheckResult::unsat);
    }
    // A width within max_width can still exhaust the configurable CNF/gate
    // budget. The symbolic circuit is built even with pinned operands.
    {
        const bv_solver::Environment env{{"x", 512}, {"y", 512}};
        const auto as = parse("(= x (_ bv3 512)) (= y (_ bv5 512)) "
                              "(= (bvmul x y) (_ bv15 512))");
        const auto r = bv_solver::check_arbitrary(env, as);
        assert(r.status == CheckResult::unknown);
        assert(r.status != CheckResult::unsat);
        assert(r.status != CheckResult::sat);
    }
    // Decidable constant equality at a large in-limit width is still sat (no
    // variables, so no gates are needed).
    {
        const auto r = bv_solver::check_arbitrary({}, parse("(= (_ bv1 4096) (_ bv1 4096))"));
        assert(r.status == CheckResult::sat);
    }
}

static void configurable_circuit_limits() {
    const bv_solver::Environment env{{"x", 256}, {"y", 256}};
    const auto terms = parse("(= x (_ bv3 256)) (= y (_ bv5 256)) "
                             "(= (bvmul x y) (_ bv15 256))");
    const bv_solver::WideLimits outer{4096, 512, 10'000'000};
    smtlib2::SatLimits limits;
    bv_solver::WorkStatistics used;
    const auto sat = bv_solver::check_arbitrary(env, terms, outer, limits, &used);
    assert(sat.status == CheckResult::sat && sat.model.at("x") == Integer(3)
           && sat.model.at("y") == Integer(5));
    assert(used.gates > 65535 && used.work < outer.max_work);
    for (const auto& t : terms) assert(bv_solver::value_arbitrary(t, env, sat.model) == Integer(1));

    const auto exhausted = [&](const char* reason) {
        const auto result = bv_solver::check_arbitrary(env, terms, outer, limits);
        assert(result.status == CheckResult::unknown && result.reason == reason && result.model.empty());
    };
    limits.max_bv_gates = 65535;
    exhausted("BV gate limit");
    limits.max_bv_gates = used.gates;
    limits.max_cnf_variables = used.cnf_variables - 1;
    exhausted("BV CNF variable limit");
    limits.max_cnf_variables = used.cnf_variables;
    limits.max_cnf_literals = used.cnf_literals - 1;
    exhausted("BV CNF literal limit");
    limits.max_cnf_literals = used.cnf_literals;
    limits.max_depth = 1;
    exhausted("BV depth limit");
    limits.max_depth = 2;
    limits.max_work = 0;
    exhausted("BV work limit");
    limits.max_work = used.work;
    assert(bv_solver::check_arbitrary(env, terms, outer, limits).model == sat.model);
    // Search alone is not sufficient: the final source replay must fit too.
    const auto starved_replay = bv_solver::check_arbitrary(env, terms,
        {outer.max_width, outer.max_bits, used.work - 1}, limits);
    assert(starved_replay.status == CheckResult::unknown && starved_replay.model.empty()
           && starved_replay.reason == "BV work limit");
}

static void checked_arithmetic_circuits() {
    const bv_solver::Environment env{{"x", 64}};
    const bv_solver::WideLimits outer{4096, 64, 10'000'000};
    const smtlib2::SatLimits limits;
    const std::string add = "(bvadd ((_ sign_extend 1) x) ((_ bv1 65)))";
    const std::string sq = "(bvmul ((_ sign_extend 64) x) ((_ sign_extend 64) x))";
    for (const auto& [expr, extend, wide_bit] :
         {std::make_tuple(add, 1, 63), std::make_tuple(sq, 64, 126)}) {
        const auto overflow = "(distinct " + expr + " ((_ sign_extend " + std::to_string(extend) +
            ") ((_ extract 63 0) " + expr + ")))";
        bv_solver::WorkStatistics single, twice;
        const auto sat = bv_solver::check_arbitrary(env, parse(overflow), outer, limits, &single);
        assert(sat.status == CheckResult::sat);
        const auto again = bv_solver::check_arbitrary(env, parse(overflow + " " + overflow), outer, limits, &twice);
        assert(again.status == CheckResult::sat && again.model == sat.model);
        assert(twice.gates == single.gates && twice.cnf_literals == single.cnf_literals + 1);
        assert(bv_solver::value_arbitrary(parse(overflow)[0], env, sat.model) == Integer(1));
        // Evaluate the intermediates at a known overflowing input as well.
        const auto x = (Integer(1) << 63) - Integer(extend == 1 ? 1 : 0);
        assert(bv_solver::value_arbitrary(parse(expr)[0], env, {{"x", x}}) == (Integer(1) << wide_bit));
    }

    // Force multiplication through CNF even for tiny widths. Enumerate signed
    // 4-bit inputs, then check both modular product and signed fit at width 8.
    const bv_solver::Environment small{{"x", 4}, {"y", 4}};
    for (int i = -8; i < 8; ++i) for (int j = -8; j < 8; ++j) {
        const auto bind = "(= x " + binlit(4, Integer((i + 16) % 16)) + ") (= y " +
                          binlit(4, Integer((j + 16) % 16)) + ") ";
        const auto product = "(bvmul ((_ sign_extend 4) x) ((_ sign_extend 4) " +
                             std::string(i == j ? "x" : "y") + "))";
        const auto expect = "(= " + product + " " + binlit(8, Integer((i * j + 256) % 256)) + ")";
        const auto fit = "(= " + product + " ((_ sign_extend 4) ((_ extract 3 0) " + product + ")))";
        const auto assertion = "(and " + expect + " " +
                               (i * j >= -8 && i * j < 8 ? fit : "(not " + fit + ")") + ")";
        assert(bv_solver::check_arbitrary(small, parse(bind + assertion)).status == CheckResult::sat);
        assert(bv_solver::check_arbitrary(small, parse(bind + "(not " + assertion + ")")).status == CheckResult::unsat);
    }

    const auto contradiction = parse("(= x (_ bv3 64)) (distinct x (_ bv3 64))");
    const auto cert = bv_solver::check_certified(env, contradiction, 64, outer.max_work, 10000000, 64, limits);
    assert(cert.result.status == CheckResult::unsat && cert.certificate);
    assert(smtlib2::check_unsat_certificate(cert.variables, cert.clauses, *cert.certificate));
    const auto no_proof = bv_solver::check_certified(env, contradiction, 64, outer.max_work, 0, 64, limits);
    assert(no_proof.result.status == CheckResult::unsat && !no_proof.certificate);
}

// Regression: all legacy behavior for widths <= 128 is unchanged, and the
// arbitrary-width path agrees with the legacy wide path at width 128.
static void regression_le128() {
    assert(bv_solver::wide_max_width == 128);
    const std::string wide = "(_ bv340282366920938463463374607431768211457 128)";
    assert(bv_solver::width_wide(parse(wide)[0], {}) == 128);
    assert(bv_solver::value_wide(parse(wide)[0], {}, {}) == Integer(1));
    assert(bv_solver::check_wide({}, parse("(= " + wide + " (_ bv1 128))")).status
           == CheckResult::sat);
    assert(bv_solver::check_wide({}, parse("(distinct " + wide + " (_ bv1 128))")).status
           == CheckResult::unsat);
    // 129-bit literals remain unsupported in the legacy wide API.
    const std::string wide_binary = "#b" + std::string(129, '1');
    assert(error_category([&] {
               (void)bv_solver::width_wide(parse(wide_binary)[0], {});
           }) == ErrorCategory::unsupported);
    // Narrow API still caps at 64.
    assert(error_category([] {
               (void)bv_solver::width(parse("(_ bv0 65)")[0], {});
           }) == ErrorCategory::unsupported);
    // Concrete value_wide result unchanged.
    assert(bv_solver::value_wide(parse("(bvadd (_ bv7 8) (_ bv3 8))")[0], {}, {})
           == Integer(10));
    // Legacy check (narrow) still decides small QF_BV.
    assert(bv_solver::check({}, parse("(= (_ bv21 4) #b0101)")).status == CheckResult::sat);
    assert(bv_solver::check({}, parse("(= (_ bv21 4) #b0100)")).status == CheckResult::unsat);
    // The additive path agrees with the legacy wide path at width 128.
    assert(bv_solver::check_arbitrary({}, parse("(= " + wide + " (_ bv1 128))")).status
           == bv_solver::check_wide({}, parse("(= " + wide + " (_ bv1 128))")).status);
    assert(bv_solver::check_arbitrary({}, parse("(distinct " + wide + " (_ bv1 128))")).status
           == CheckResult::unsat);
    // width_arbitrary / literal_arbitrary / value_arbitrary at a <= 128 width.
    assert(bv_solver::width_arbitrary(parse(wide)[0], {}) == 128);
    assert(bv_solver::value_arbitrary(parse(wide)[0], {}, {}) == Integer(1));
    assert(bv_solver::literal_arbitrary(128, Integer(1)) == "#b" + std::string(127, '0') + "1");
}

int main() {
    regression_le128();
    // A generous explicit work budget keeps the bit-blasted CDCL decidable at
    // 512 bits. Small budgets are exercised separately (they must return
    // unknown, never a fabricated sat/unsat).
    const bv_solver::WideLimits lim{4096, 16384, 1000000000};
    for (unsigned w : {129u, 256u, 512u}) {
        value_battery(w);
        sat_unsat_at(w, lim);
    }
    // The default WideLimits (no explicit limits) are already sufficient for a
    // wide SAT check: `check_arbitrary(env, assertions)` must be decidable.
    {
        const unsigned w = 512;
        const auto r = bv_solver::check_arbitrary({{"x", w}, {"y", w}}, parse("(= x y)"));
        assert(r.status == CheckResult::sat);
        assert(r.model.at("x") == r.model.at("y"));
    }
    limits_and_unknown();
    configurable_circuit_limits();
    checked_arithmetic_circuits();
    std::puts("bv_wide: ok");
    return 0;
}
