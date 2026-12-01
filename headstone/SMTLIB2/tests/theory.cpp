#ifdef NDEBUG
#undef NDEBUG
#endif
#include <smtlib2/theory.hpp>
#include <smtlib2/lia_solver.hpp>
#include <smtlib2/ints.hpp>
#include <cassert>
#include <stdexcept>
#include <utility>

using namespace smtlib2;

template<class Exception, class Function>
void expect_throw(Function f) {
    bool caught = false;
    try { f(); } catch (const Exception&) { caught = true; }
    assert(caught);
}

int main() {
    const auto large = parse_numeral("1234567890123456789012345678901234567890");
    assert(large.to_string() == "1234567890123456789012345678901234567890");
    assert(parse_numeral("0").is_zero());
    for (auto bad : {"", "00", "012", "-1", "+1", " 1", "1 ", "0x10", "1.0", "1e5"})
        expect_throw<std::invalid_argument>([=] { parse_numeral(bad); });
    for (auto bad : {"", ".1", "1.", "00.1", "1.2.3", "-1.5", "+1.5", "1.0e1", "1.0 "})
        expect_throw<std::invalid_argument>([=] { parse_decimal(bad); });

    for (int a = -32; a <= 32; ++a) {
        for (int b = -8; b <= 8; ++b) {
            if (b == 0) continue;
            const int modulus = b < 0 ? -b : b;
            const int remainder = (a % modulus + modulus) % modulus;
            auto [q, r] = euclidean_divmod(Integer(a), Integer(b));
            assert(q == Integer((a - remainder) / b) && r == Integer(remainder));
        }
    }
    const Integer divisor("1234567890123456789");
    const auto wide_quotient = large * large;
    auto [q, r] = euclidean_divmod(-wide_quotient * divisor + 42, -divisor);
    assert(q == wide_quotient && r == 42);
    expect_throw<std::domain_error>([] { euclidean_divmod(1, 0); });

    const Rational half(1, 2), third(1, 3), zero, one(1);
    assert(half == Rational(-2, -4));
    assert(-half == Rational(2, -4));
    assert(zero == Rational(0, -17));
    assert(zero.denominator() == 1 && zero.numerator().is_zero());
    assert(half + third == Rational(5, 6));
    assert(half - third == Rational(1, 6));
    assert(half * third == Rational(1, 6));
    assert(half / -third == Rational(-3, 2));
    assert(half.floor() == 0 && (-half).floor() == -1 && one.floor() == 1);
    assert(!half.is_integer() && one.is_integer());
    assert(-half < zero && half > third && half >= half && third <= half && half != third);
    assert(Rational(large * 6, large * 8) == Rational(3, 4));
    expect_throw<std::domain_error>([] { Rational(1, 0); });
    expect_throw<std::domain_error>([&] { (void)(one / zero); });
    assert(parse_decimal("0.000") == zero);
    assert(parse_decimal("0.500") == half);
    assert(parse_decimal("0.00050") == Rational(1, 2000));
    assert(parse_decimal("1234567890123456789012345678901234567890.125") ==
           Rational(large * 8 + 1, 8));

    Rational source(2, 3);
    Rational dest(std::move(source));
    assert(source == dest);
    dest = half;
    assert(dest == half);

    // Bounded exact LIA: 2*x + y = 1, x >= 1, y >= -2.
    LiaProblem p{{{Integer(-2), Integer(2)}, {Integer(-2), Integer(2)}},
                 {{{2, 1}, -1, LiaRelation::eq}, {{1, 0}, -1, LiaRelation::ge}}};
    auto solved = solve_lia(p);
    assert(solved.status == CheckResult::sat && check_lia_model(p, solved.model));
    assert(solved.model[0] == 1 && solved.model[1] == -1);
    assert(!check_lia_model(p, {1, 0}));
    assert(!check_lia_model(p, {1}));
    assert(!check_lia_model(p, solved.model, 0));
    p.constraints.push_back({{1, 0}, 0, LiaRelation::le});
    auto unsat = solve_lia(p);
    assert(unsat.status == CheckResult::unsat);
    assert(check_lia_certificate(p, unsat.certificate));
    assert(!check_lia_certificate(p, unsat.certificate, 0));
    auto bad_proof = unsat.certificate;
    bad_proof.violated.pop_back();
    assert(!check_lia_certificate(p, bad_proof));
    bad_proof = unsat.certificate;
    bad_proof.violated.push_back(0);
    assert(!check_lia_certificate(p, bad_proof));
    bad_proof = unsat.certificate;
    bad_proof.violated[0] = p.constraints.size();
    assert(!check_lia_certificate(p, bad_proof));
    assert(solve_lia(p, 1).status == CheckResult::unknown);
    assert(solve_lia(p, 1).certificate.violated.empty());

    LiaProblem constant{{}, {{{}, 1, LiaRelation::le}}};
    auto no_variables = solve_lia(constant);
    assert(no_variables.status == CheckResult::unsat);
    assert(check_lia_certificate(constant, no_variables.certificate));
    constant.constraints.clear();
    assert(solve_lia(constant).status == CheckResult::sat);
    assert(!check_lia_certificate(constant, no_variables.certificate));
    LiaProblem malformed{{{1, 0}}, {}};
    assert(solve_lia(malformed).status == CheckResult::unknown);
    malformed = {{{0, 1}}, {{{}, 0, LiaRelation::eq}}};
    assert(solve_lia(malformed).status == CheckResult::unknown);
    malformed.constraints[0].coefficients.push_back(1);
    malformed.constraints[0].relation = static_cast<LiaRelation>(99);
    assert(solve_lia(malformed).status == CheckResult::unknown);
    LiaProblem wide{{{large, large + 1}}, {{{1}, -large - 1, LiaRelation::eq}}};
    auto wide_result = solve_lia(wide);
    assert(wide_result.status == CheckResult::sat && wide_result.model[0] == large + 1);
    assert(check_lia_model(wide, wide_result.model));

    // Exhaustive differential oracle for small one-variable problems.
    for (int a = -2; a <= 2; ++a) for (int b = -3; b <= 3; ++b)
        for (auto relation : {LiaRelation::le, LiaRelation::eq, LiaRelation::ge}) {
            LiaProblem small{{{-2, 2}}, {{{a}, b, relation}}};
            bool exists = false;
            for (int x = -2; x <= 2; ++x) {
                int value = a * x + b;
                exists |= relation == LiaRelation::le ? value <= 0 :
                          relation == LiaRelation::eq ? value == 0 : value >= 0;
            }
            auto answer = solve_lia(small);
            assert(answer.status == (exists ? CheckResult::sat : CheckResult::unsat));
            if (exists) assert(check_lia_model(small, answer.model));
            else assert(check_lia_certificate(small, answer.certificate));
        }

    // The adapter plugin requires the exact supported trail and rejects
    // backtracked/negative assignments without inventing conflicts.
    ints::Environment env{"x"};
    auto problem = ints::translate(env, parse("(and (<= 0 x) (<= x 2) (= x 3))"));
    ints::Plugin plugin(problem, 100000);
    std::vector<int> explanation;
    assert(plugin.check(explanation) == TheoryCheck::incomplete && explanation.empty());
    plugin.assign(-1, 0);
    assert(plugin.check(explanation) == TheoryCheck::incomplete && explanation.empty());
    plugin.backtrack(0);
    plugin.assign(1, 0);
    assert(plugin.check(explanation) == TheoryCheck::conflict);
    assert(explanation == std::vector<int>{-1});
    assert(check_lia_certificate(problem.box, plugin.result().certificate));
    plugin.backtrack(0);
    assert(!plugin.construct_model());
    ints::Plugin exhausted(problem, 0);
    exhausted.assign(1, 0);
    assert(exhausted.check(explanation) == TheoryCheck::incomplete && explanation.empty());

    const TheoryCapabilities caps;
    assert(!caps.integers && !caps.reals && !caps.bit_vectors &&
           !caps.arrays && !caps.floating_point && !caps.quantifiers);
}
