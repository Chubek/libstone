#include <smtlib2/sygus.hpp>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace sy = smtlib2::sygus;
namespace {
#include "sygus_queries.inc"

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void rejects(std::string_view script, smtlib2::ErrorCategory category) {
    try {
        sy::solve(script);
    } catch (const smtlib2::Error& e) {
        require(e.category() == category, "wrong SyGuS error category");
        require(e.span().begin.offset > 0, "missing SyGuS source span");
        return;
    }
    throw std::runtime_error("expected a SyGuS error");
}

void check(std::string_view input, std::string_view expected_definition) {
    const auto result = sy::solve(input);
    if (result.status != sy::Status::solution) std::cerr << result.reason << '\n';
    require(result.status == sy::Status::solution && result.definition.has_value(), "expected solution");
    const auto definition = smtlib2::print(*result.definition);
    if (definition != expected_definition) std::cerr << definition << '\n';
    require(definition == expected_definition, "wrong definition or grammar derivation");
    const auto repeat = sy::solve(input);
    require(sy::render(result) == sy::render(repeat) && result.work == repeat.work &&
            result.candidates == repeat.candidates && result.work > 0 && result.candidates > 0,
            "nondeterministic synthesis");
}
}

int main() {
    try {
        check(int_add, "(define-fun target ((x0 Int)) Int (+ x0 (- 1)))");
        check(packed_add, "(define-fun target ((x0 (_ BitVec 65))) (_ BitVec 65) "
                          "(ls_add x0 #b11111111111111111111111111111111111111111111111111111111111111111))");
        check(int_square, "(define-fun target ((x0 Int)) Int (* x0 x0))");
        check(packed_square, "(define-fun target ((x0 (_ BitVec 65))) (_ BitVec 65) (ls_mul x0 x0))");
        check(packed_less, "(define-fun target ((x0 (_ BitVec 65)) (x1 (_ BitVec 65))) (_ BitVec 2) (ls_lt x0 x1))");
        std::string overflow(packed_square.substr(0, packed_square.find("(check-synth)")));
        overflow += "(constraint (= (target (concat #b1 #x7fffffffffffffff))"
                    " (concat #b0 #x0000000000000001)))(check-synth)";
        check(overflow, "(define-fun target ((x0 (_ BitVec 65))) (_ BitVec 65) (ls_mul x0 x0))");
        // Turning the result's definedness bit on cannot validate the same term.
        overflow.replace(overflow.rfind("#b0"), 3, "#b1");
        sy::SearchLimits two_rounds;
        two_rounds.max_depth = 2;
        const auto invalid_overflow = sy::solve(overflow, two_rounds);
        require(invalid_overflow.status == sy::Status::unknown && !invalid_overflow.definition,
                "overflowing candidate was accepted as defined");

        // The first candidate matches one valuation only. Testing just the
        // first assignment (zero) would incorrectly accept it.
        constexpr std::string_view universal =
            "(set-logic BV)(declare-var x (_ BitVec 2))"
            "(synth-fun f ((a (_ BitVec 2))) (_ BitVec 2)"
            " ((N (_ BitVec 2))) ((N (_ BitVec 2) (#b00 a))))"
            "(constraint (= (f x) x))(check-synth)";
        check(universal, "(define-fun f ((a (_ BitVec 2))) (_ BitVec 2) a)");
        sy::SearchLimits limits;
        limits.max_universal_bits = 1;
        auto refusal = sy::solve(universal, limits);
        require(refusal.status == sy::Status::unknown && !refusal.definition &&
                refusal.reason == "SyGuS universal bit limit", "expected universal valuation limit");

        // Exhaust the finite grammar, with an alias cycle that adds no terms.
        constexpr std::string_view finite =
            "(set-logic LIA)(synth-fun f () Int ((N Int)(A Int))"
            " ((N Int (A)) (A Int (0 1 N))))(constraint (= f 2))(check-synth)";
        const auto exhausted = sy::solve(finite);
        require(exhausted.status == sy::Status::infeasible && exhausted.candidates == 2 &&
                !exhausted.definition && sy::render(exhausted) == "infeasible", "expected finite exhaustion");

        constexpr std::string_view recursive =
            "(set-logic LIA)(synth-fun f () Int ((N Int)) ((N Int (0 (+ N 1)))))"
            "(constraint (= f 3))(check-synth)";
        check(recursive, "(define-fun f () Int (+ (+ (+ 0 1) 1) 1))");
        for (auto bound : {&sy::SearchLimits::max_depth, &sy::SearchLimits::max_terms,
                           &sy::SearchLimits::max_term_nodes, &sy::SearchLimits::max_work}) {
            limits = {};
            limits.*bound = 1;
            refusal = sy::solve(recursive, limits);
            require(refusal.status == sy::Status::unknown && !refusal.definition &&
                    !refusal.reason.empty() && sy::render(refusal) == "unknown", "lost a search limit");
        }
        limits = {};
        limits.reader.max_depth = 1;
        refusal = sy::solve(recursive, limits);
        require(refusal.status == sy::Status::unknown && !refusal.definition, "lost a reader limit");

        // A bad unreachable rule is rejected before accepting the first candidate.
        rejects("(set-logic LIA)(synth-fun f () Int ((N Int)(A Int))"
                " ((N Int (0)) (A Int (true))))(check-synth)", smtlib2::ErrorCategory::semantic);
        rejects("(set-logic BV)(synth-fun f () (_ BitVec 2)"
                " ((N (_ BitVec 2))) ((N (_ BitVec 2) ((_ bv4 2)))))"
                "(check-synth)", smtlib2::ErrorCategory::semantic);
        rejects("(set-logic LIA)(synth-fun f () Int ((N Int)) ((N Int (0))))",
                smtlib2::ErrorCategory::syntax);
        for (const auto script : {
                 "(set-logic LIA)(declare-var x Int)(synth-fun f ((a Int)) Int ((N Int)) ((N Int (a))))(constraint (= (f x) x))(check-synth)",
                 "(set-logic LIA)(synth-fun f ((a Int)) Int ((N Int)) ((N Int ((* a a)))))(check-synth)",
                 "(set-logic BV)(synth-fun f () Bool ((N Bool)) ((N Bool ((Constant Bool)))))(check-synth)",
                 "(set-logic LIA)(synth-fun f () Int)(check-synth)"}) {
            refusal = sy::solve(script);
            require(refusal.status == sy::Status::unsupported && !refusal.definition &&
                    sy::render(refusal) == "unsupported", "unsupported SyGuS input misclassified");
        }
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
