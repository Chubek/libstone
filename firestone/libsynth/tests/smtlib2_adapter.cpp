#include "LibSynth.hpp"

#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace libstone::firestone::synth;
using I = std::int64_t;

namespace {
constexpr std::string_view model_script =
    "(set-option :produce-models true)\n"
    "(set-logic QF_BV)\n"
    "(declare-fun x0 () Bool)\n"
    "(declare-fun x1 () (_ BitVec 64))\n"
    "(assert x0)\n"
    "(assert (= x1 (_ bv7 64)))\n"
    "(check-sat)\n";

constexpr std::string_view negative_script =
    "(set-option :produce-models true)\n"
    "(set-logic QF_BV)\n"
    "(declare-fun x0 () Bool)\n"
    "(declare-fun x1 () (_ BitVec 64))\n"
    "(assert (not x0))\n"
    "(assert (= x1 (_ bv18446744073709551615 64)))\n"
    "(check-sat)\n";

constexpr std::string_view unsat_script =
    "(set-logic QF_BV)\n"
    "(declare-fun x0 () (_ BitVec 64))\n"
    "(assert (distinct x0 x0))\n"
    "(check-sat)\n";

constexpr std::string_view unsupported_script =
    "(set-logic BV)\n"
    "(check-sat)\n";
} // namespace

int main() {
    SmtLib2Solver solver;
    const std::vector<std::string> names{"x0", "x1"};
    const auto names_span = std::span<const std::string>(names);

    if (solver(unsat_script) != SmtStatus::Unsat) return 1;
    Smtlib2Solver alias;
    if (alias(unsat_script) != SmtStatus::Unsat) return 2;
    if (solver(unsupported_script) != SmtStatus::Unknown) return 3;
    if (solver(model_script) != SmtStatus::Sat) return 4;

    const auto model = solver(model_script, names_span);
    if (model.status != SmtStatus::Sat || !model.inputs || model.inputs->size() != 2 ||
        !std::holds_alternative<bool>((*model.inputs)[0]) ||
        std::get<bool>((*model.inputs)[0]) != true ||
        !std::holds_alternative<I>((*model.inputs)[1]) ||
        std::get<I>((*model.inputs)[1]) != 7)
        return 5;

    const auto negative = solver(negative_script, names_span);
    if (negative.status != SmtStatus::Sat || !negative.inputs ||
        negative.inputs->size() != 2 || std::get<bool>((*negative.inputs)[0]) != false ||
        std::get<I>((*negative.inputs)[1]) != -1)
        return 6;

    const std::vector<std::string> bad_names{"x0; (exit)"};
    if (solver(model_script, std::span<const std::string>(bad_names)).status != SmtStatus::Unknown)
        return 7;

    const auto x = Expr::input(0, Sort::Int);
    const auto y = Expr::input(1, Sort::Int);
    const auto one = Expr::literal(I{1});
    const auto max = Expr::literal(std::numeric_limits<I>::max());

    Contract identity{{Sort::Int}, Sort::Int, {}, {}};
    if (verify_symbolic_refinement(identity, x) != Verification::Valid) return 8;

    Contract post_max{{Sort::Int}, Sort::Int, {}, Expr::apply(Op::Eq, {y, max})};
    const auto witness = verify_symbolic_refinement_with_witness(post_max, x);
    if (witness.status != Verification::Counterexample || !witness.witness ||
        witness.witness->size() != 1 || std::get<I>((*witness.witness)[0]) != 0)
        return 9;

    const auto inc = Expr::apply(Op::Add, {x, one});
    Contract inc_contract{{Sort::Int}, Sort::Int, {}, {}};
    if (verify_symbolic_refinement(inc_contract, inc) != Verification::Unknown) return 10;
    if (verify_symbolic_refinement_with_witness(inc_contract, inc).status != Verification::Unknown)
        return 11;
    auto oracle = symbolic_reference_oracle({Sort::Int}, inc);
    const auto oracle_answer = oracle(inc);
    if (oracle_answer.status != Verification::Unknown || oracle_answer.limited) return 12;

    Grammar grammar({Sort::Bool, Sort::Bool});
    const auto root = grammar.add_hole("Guard", Sort::Bool);
    const auto lhs = grammar.add_hole("Left", Sort::Bool);
    const auto rhs = grammar.add_hole("NotRhs", Sort::Bool);
    const auto raw = grammar.add_hole("Right", Sort::Bool);
    const auto a = Expr::input(0, Sort::Bool);
    const auto b = Expr::input(1, Sort::Bool);
    const auto reference = Expr::apply(Op::And, {a, Expr::apply(Op::Not, {b})});
    grammar.add_leaf(root, Expr::literal(false));
    grammar.add_leaf(root, Expr::literal(true));
    grammar.add_leaf(lhs, a);
    grammar.add_leaf(raw, b);
    grammar.add_rule(rhs, Op::Not, {raw});
    grammar.add_rule(root, Op::And, {lhs, rhs});
    auto cegis_oracle = symbolic_reference_oracle(grammar.signature(), reference);
    const auto cegis_result = cegis(grammar, root, {}, cegis_oracle, {4, 1000, 100});
    if (cegis_result.search.status != SearchStatus::Found ||
        !TermEqual{}(cegis_result.search.term, reference) ||
        cegis_result.oracle_calls != 3 || cegis_result.counterexamples.size() != 2)
        return 13;

    Grammar simple({Sort::Int});
    const auto simple_root = simple.add_hole("Result", Sort::Int);
    simple.add_leaf(simple_root, x);
    simple.add_leaf(simple_root, one);
    simple.add_rule(simple_root, Op::Add, {simple_root, simple_root});
    Contract simple_identity{{Sort::Int}, Sort::Int, {}, Expr::apply(Op::Eq, {x, y})};
    const auto synthesized = synthesize_symbolic_refinement(
        simple, simple_root, simple_identity, {1, 100, 100}, Strategy::TypeDirected);
    if (synthesized.status != SearchStatus::Found || synthesized.term != x ||
        synthesized.solver_calls == 0)
        return 14;

    return 0;
}
