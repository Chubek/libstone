#include "LibSynth.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

using namespace libstone::firestone::synth;
using I = std::int64_t;

namespace {
constexpr I kMax = std::numeric_limits<I>::max();
constexpr I kMin = std::numeric_limits<I>::min();

bool has(std::string_view text, std::string_view needle) {
    return text.find(needle) != std::string_view::npos;
}

bool evaluates_to(const Term& term, std::span<const Value> inputs, Value expected) {
    const auto result = evaluate(term, inputs);
    return result && *result == expected;
}
} // namespace

int main() {
    const auto zero = Expr::literal(I{0});
    const auto one = Expr::literal(I{1});
    const auto two = Expr::literal(I{2});
    const auto minus_one = Expr::literal(I{-1});
    const auto max_lit = Expr::literal(kMax);
    const auto min_lit = Expr::literal(kMin);
    const auto x = Expr::input(0, Sort::Int);

    // A zero-arity domain has one empty tuple; an empty coordinate has none.
    Contract zero_contract{{}, Sort::Int, {}, {}};
    const auto finite_zero = verify_refinement(zero_contract, one, {}, 1);
    if (finite_zero.status != Verification::Valid || finite_zero.checked != 1 ||
        finite_zero.applicable != 1 || finite_zero.witness) return 1;
    Contract one_input{{Sort::Int}, Sort::Int, {}, {}};
    FiniteDomain no_states{{}};
    const auto finite_empty = verify_refinement(one_input, x, no_states);
    if (finite_empty.status != Verification::Valid || finite_empty.checked != 0 ||
        finite_empty.applicable != 0 || finite_empty.witness) return 2;
    try {
        (void)verify_refinement(zero_contract, one, FiniteDomain{{I{1}}});
        return 3;
    } catch (const std::invalid_argument&) {}
    try {
        (void)verify_refinement(Contract{{Sort::Bool}, Sort::Int, {}, {}}, one,
                                FiniteDomain{{I{1}}});
        return 4;
    } catch (const std::invalid_argument&) {}

    // A definite counterexample survives a row cap; no tuples are vacuously valid.
    Contract capped_contract{{Sort::Int}, Sort::Int, {},
                             Expr::apply(Op::Eq, {Expr::input(1, Sort::Int), one})};
    FiniteDomain capped_domain{{I{0}, I{1}}};
    const auto capped = verify_refinement(capped_contract, x, capped_domain, 1);
    if (capped.status != Verification::Counterexample || capped.checked != 1 ||
        capped.witness != Inputs{I{0}}) return 5;

    // Maximal constants sit on either side of the checked arithmetic boundary.
    if (!evaluates_to(Expr::apply(Op::Add, {max_lit, zero}), {}, Value{kMax}) ||
        !evaluates_to(Expr::apply(Op::Sub, {min_lit, zero}), {}, Value{kMin}) ||
        !evaluates_to(Expr::apply(Op::Mul, {min_lit, one}), {}, Value{kMin})) return 6;
    const auto overflow = Expr::apply(Op::Add, {max_lit, one});
    if (evaluate(overflow, {}) ||
        evaluate(Expr::apply(Op::Sub, {min_lit, one}), {}) ||
        evaluate(Expr::apply(Op::Mul, {min_lit, minus_one}), {})) return 7;
    const auto max_plus_min = Expr::apply(Op::Add, {max_lit, min_lit});
    const auto constants_script = export_refinement_smt(zero_contract, max_plus_min).violations;
    if (!evaluates_to(max_plus_min, {}, Value{I{-1}}) ||
        !has(constants_script, "(_ bv9223372036854775807 64)") ||
        !has(constants_script, "(_ bv9223372036854775808 64)") ||
        !has(constants_script, "(_ sign_extend 1)")) return 8;

    // Only the selected branch of and/or/ite is evaluated.
    const auto false_lit = Expr::literal(false);
    const auto true_lit = Expr::literal(true);
    const auto seven = Expr::literal(I{7});
    const auto bad_bool = Expr::apply(Op::Eq, {overflow, one});
    if (!evaluates_to(Expr::apply(Op::And, {false_lit, bad_bool}), {}, Value{false}) ||
        !evaluates_to(Expr::apply(Op::Or, {true_lit, bad_bool}), {}, Value{true}) ||
        !evaluates_to(Expr::apply(Op::Ite, {false_lit, overflow, seven}), {}, Value{I{7}}))
        return 9;
    if (evaluate(Expr::apply(Op::And, {true_lit, bad_bool}), {}) ||
        evaluate(Expr::apply(Op::Or, {false_lit, bad_bool}), {}) ||
        evaluate(Expr::apply(Op::Ite, {true_lit, overflow, seven}), {})) return 10;
    const auto condition = Expr::input(0, Sort::Bool);
    const auto and_query = export_refinement_smt(
        Contract{{Sort::Bool}, Sort::Bool, {}, {}},
        Expr::apply(Op::And, {condition, bad_bool})).violations;
    const auto or_query = export_refinement_smt(
        Contract{{Sort::Bool}, Sort::Bool, {}, {}},
        Expr::apply(Op::Or, {condition, bad_bool})).violations;
    const auto ite_query = export_refinement_smt(
        Contract{{Sort::Bool}, Sort::Int, {}, {}},
        Expr::apply(Op::Ite, {condition, overflow, seven})).violations;
    if (!has(and_query, "(or (not x0) ") || !has(or_query, "(or x0 ") ||
        !has(ite_query, "(ite x0 ")) return 11;

    // This literal makes (+ 1 2) and (- 1 N) share a structural fingerprint.
    // The enumerators must compare structure before discarding either term.
    const auto collision = Expr::literal(static_cast<I>(-3121481472094832306LL));
    const auto add_term = Expr::apply(Op::Add, {one, two});
    const auto sub_term = Expr::apply(Op::Sub, {one, collision});
    if (add_term->structural_key() != sub_term->structural_key() ||
        TermEqual{}(add_term, sub_term)) return 12;
    std::unordered_set<Term, TermHash, TermEqual> seen;
    if (!seen.insert(add_term).second || !seen.insert(sub_term).second ||
        seen.size() != 2) return 13;
    Grammar collision_grammar;
    const auto collision_root = collision_grammar.add_hole("R", Sort::Int);
    const auto lhs = collision_grammar.add_hole("L", Sort::Int);
    const auto rhs = collision_grammar.add_hole("S", Sort::Int);
    collision_grammar.add_leaf(lhs, one);
    collision_grammar.add_leaf(rhs, two);
    collision_grammar.add_leaf(rhs, collision);
    collision_grammar.add_rule(collision_root, Op::Add, {lhs, rhs});
    collision_grammar.add_rule(collision_root, Op::Sub, {lhs, rhs});
    const std::vector<std::string> expected{
        term_text(add_term),
        term_text(Expr::apply(Op::Add, {one, collision})),
        term_text(Expr::apply(Op::Sub, {one, two})),
        term_text(sub_term),
    };
    for (auto strategy : {Strategy::BottomUp, Strategy::TypeDirected}) {
        std::vector<std::string> visited;
        const auto report = enumerate_candidates(collision_grammar, collision_root,
            {3, 10000, 100}, strategy, [&](const Term& term) {
                visited.push_back(term_text(term));
                return false;
            });
        if (report.status != SearchStatus::Exhausted || visited.size() != expected.size())
            return 14;
        for (const auto& text : expected)
            if (std::count(visited.begin(), visited.end(), text) != 1) return 14;
    }

    // One script's Unknown is not a second query, a model, or a proof.
    Contract with_predicate{{Sort::Int}, Sort::Int, {}, Expr::literal(true)};
    std::size_t first_calls = 0;
    const auto first_unknown = verify_symbolic_refinement(with_predicate, x,
        [&](std::string_view) { ++first_calls; return SmtStatus::Unknown; });
    if (first_unknown != Verification::Unknown || first_calls != 1) return 15;
    std::size_t second_calls = 0;
    const auto second_unknown = verify_symbolic_refinement(with_predicate, x,
        [&](std::string_view) {
            return ++second_calls == 1 ? SmtStatus::Unsat : SmtStatus::Unknown;
        });
    if (second_unknown != Verification::Unknown || second_calls != 2) return 16;
    std::size_t sat_calls = 0;
    const auto second_sat = verify_symbolic_refinement(with_predicate, x,
        [&](std::string_view) {
            return ++sat_calls == 1 ? SmtStatus::Unsat : SmtStatus::Sat;
        });
    if (second_sat != Verification::Unknown || sat_calls != 2) return 17;
    try {
        (void)verify_symbolic_refinement(with_predicate, x, [](std::string_view) {
            return static_cast<SmtStatus>(99);
        });
        return 18;
    } catch (const std::invalid_argument&) {}
    try {
        (void)verify_symbolic_refinement_with_witness(with_predicate, x,
            [](std::string_view, std::span<const std::string>) {
                return SmtModelAnswer{SmtStatus::Sat};
            });
        return 19;
    } catch (const std::invalid_argument&) {}
    try {
        (void)verify_symbolic_refinement_with_witness(with_predicate, x,
            [](std::string_view, std::span<const std::string>) {
                return SmtModelAnswer{SmtStatus::Unsat, Inputs{I{1}}};
            });
        return 20;
    } catch (const std::invalid_argument&) {}
    try {
        (void)verify_symbolic_refinement_with_witness(with_predicate, x,
            [](std::string_view, std::span<const std::string>) {
                return SmtModelAnswer{static_cast<SmtStatus>(99)};
            });
        return 21;
    } catch (const std::invalid_argument&) {}

    // Sat for a zero-parameter contract needs no model; LibSynth replays the
    // empty tuple itself. Other signatures need a well-typed refuting model.
    Contract zero_violation{{}, Sort::Int, {},
                            Expr::apply(Op::Eq, {Expr::input(0, Sort::Int), two})};
    std::size_t witness_calls = 0;
    const auto empty_witness = verify_symbolic_refinement_with_witness(zero_violation, one,
        [&](std::string_view, std::span<const std::string> names) {
            ++witness_calls;
            return names.empty() ? SmtModelAnswer{SmtStatus::Sat}
                                 : SmtModelAnswer{SmtStatus::Unknown};
        });
    if (empty_witness.status != Verification::Counterexample ||
        empty_witness.reason != Violation::FalsePostcondition ||
        empty_witness.checked != 1 || !empty_witness.witness ||
        !empty_witness.witness->empty() || witness_calls != 1) return 22;
    try {
        (void)verify_symbolic_refinement_with_witness(one_input, x,
            [](std::string_view, std::span<const std::string>) {
                return SmtModelAnswer{SmtStatus::Sat, Inputs{true}};
            });
        return 23;
    } catch (const std::invalid_argument&) {}

    // SearchStatus::Unknown, Limit and Exhausted describe different outcomes.
    Grammar simple({Sort::Int});
    const auto simple_root = simple.add_hole("Result", Sort::Int);
    simple.add_leaf(simple_root, x);
    Contract simple_contract{{Sort::Int}, Sort::Int, {}, {}};
    SearchBudget normal{1, 100, 100};
    normal.max_solver_calls = 8;
    std::size_t unknown_calls = 0;
    const auto unknown_search = synthesize_symbolic_refinement(simple, simple_root,
        simple_contract, [&](std::string_view) {
            ++unknown_calls;
            return SmtStatus::Unknown;
        }, normal);
    if (unknown_search.status != SearchStatus::Unknown || unknown_search.term ||
        unknown_search.solver_calls != 1 || unknown_calls != 1) return 24;
    SearchBudget no_calls = normal;
    no_calls.max_solver_calls = 0;
    std::size_t capped_calls = 0;
    const auto capped_search = synthesize_symbolic_refinement(simple, simple_root,
        simple_contract, [&](std::string_view) {
            ++capped_calls;
            return SmtStatus::Unsat;
        }, no_calls);
    if (capped_search.status != SearchStatus::Limit || capped_search.term ||
        capped_search.solver_calls != 0 || capped_calls != 0) return 25;
    SearchBudget elapsed = normal;
    elapsed.deadline = std::chrono::steady_clock::time_point::min();
    std::size_t deadline_calls = 0;
    const auto deadline_search = synthesize_symbolic_refinement(simple, simple_root,
        simple_contract, [&](std::string_view) {
            ++deadline_calls;
            return SmtStatus::Unsat;
        }, elapsed);
    if (deadline_search.status != SearchStatus::Limit || deadline_search.term ||
        deadline_search.solver_calls != 0 || deadline_calls != 0) return 26;
    Grammar no_rules({Sort::Int});
    const auto no_rules_root = no_rules.add_hole("Result", Sort::Int);
    const auto exhausted_search = synthesize_symbolic_refinement(no_rules, no_rules_root,
        simple_contract, [](std::string_view) { return SmtStatus::Unsat; }, normal);
    if (exhausted_search.status != SearchStatus::Exhausted || exhausted_search.term ||
        exhausted_search.solver_calls != 0) return 27;

    // OracleAnswer::limited is a resource boundary, not a logical Unknown.
    std::size_t oracle_calls = 0;
    auto undecided_oracle = symbolic_reference_oracle(Signature{Sort::Int}, x,
        [&](std::string_view, std::span<const std::string>) {
            ++oracle_calls;
            return SmtModelAnswer{SmtStatus::Unknown};
        }, normal);
    const auto undecided = undecided_oracle(x);
    if (undecided.status != Verification::Unknown || undecided.limited ||
        undecided.counterexample || oracle_calls != 1) return 28;
    std::size_t limited_calls = 0;
    auto limited_oracle = symbolic_reference_oracle(Signature{Sort::Int}, x,
        [&](std::string_view, std::span<const std::string>) {
            ++limited_calls;
            return SmtModelAnswer{SmtStatus::Unknown};
        }, no_calls);
    const auto limited = limited_oracle(x);
    if (limited.status != Verification::Unknown || !limited.limited ||
        limited.counterexample || limited_calls != 0) return 29;
    const auto limited_cegis = cegis(simple, simple_root, {}, limited_oracle, normal);
    if (limited_cegis.search.status != SearchStatus::Limit || limited_cegis.search.term ||
        limited_cegis.oracle_calls != 1) return 30;
    const auto unknown_cegis = cegis(simple, simple_root, {},
        [](const Term&) { return OracleAnswer{Verification::Unknown, {}}; }, normal);
    if (unknown_cegis.search.status != SearchStatus::Unknown || unknown_cegis.search.term)
        return 31;

    // Unproductive grammars and zero-capacity budgets have stable outcomes.
    Grammar empty;
    const auto empty_root = empty.add_hole("Empty", Sort::Int);
    Grammar cycle;
    const auto cycle_root = cycle.add_hole("Cycle", Sort::Int);
    cycle.add_rule(cycle_root, Op::Add, {cycle_root, cycle_root});
    auto exhausted_enumeration = [](const Grammar& grammar, HoleId hole, Strategy strategy) {
        bool visited = false;
        const auto report = enumerate_candidates(grammar, hole, {1, 100, 100}, strategy,
            [&](const Term&) { visited = true; return false; });
        return report.status == SearchStatus::Exhausted && !visited && report.retained == 0;
    };
    SearchBudget no_retained{1, 100, 0};
    SearchBudget zero_size{0, 100, 100};
    for (auto strategy : {Strategy::BottomUp, Strategy::TypeDirected}) {
        if (!exhausted_enumeration(empty, empty_root, strategy) ||
            !exhausted_enumeration(cycle, cycle_root, strategy)) return 32;
        bool visited = false;
        auto no_terms = enumerate_candidates(simple, simple_root, no_retained, strategy,
            [&](const Term&) { visited = true; return false; });
        if (no_terms.status != SearchStatus::Limit || visited) return 33;
        visited = false;
        auto no_size = enumerate_candidates(simple, simple_root, zero_size, strategy,
            [&](const Term&) { visited = true; return false; });
        if (no_size.status != SearchStatus::Exhausted || visited) return 33;
    }

    // A zero-parameter SyGuS program and solver-level Unknown replies.
    Grammar boolean;
    const auto boolean_root = boolean.add_hole("B", Sort::Bool);
    boolean.add_leaf(boolean_root, Expr::literal(true));
    const auto sygus_script = export_sygus(boolean, boolean_root, {});
    if (!has(sygus_script, "(synth-fun target () (_ BitVec 2)") ||
        !has(sygus_script, "(check-synth)\n") || has(sygus_script, "(constraint"))
        return 34;
    const auto bare = import_sygus(boolean, boolean_root, {},
        "(define-fun target () (_ BitVec 2) #b11)");
    if (bare.status != SearchStatus::Found || !bare.term ||
        !evaluates_to(bare.term, {}, Value{true})) return 35;
    for (std::string_view reply : std::vector<std::string_view>{"unknown", "fail", "infeasible"}) {
        const auto result = import_sygus(boolean, boolean_root, {}, reply);
        if (result.status != SearchStatus::Unknown || result.term) return 36;
    }
    Grammar unproductive;
    const auto unproductive_root = unproductive.add_hole("Empty", Sort::Bool);
    try {
        (void)export_sygus(unproductive, unproductive_root, {});
        return 37;
    } catch (const std::invalid_argument&) {}

    return 0;
}
