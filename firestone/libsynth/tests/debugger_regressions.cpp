#include "LibSynth.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace libstone::firestone::synth;
using I = std::int64_t;

namespace {
Grammar one_leaf() {
    Grammar g({Sort::Int});
    const auto root = g.add_hole("Result", Sort::Int);
    g.add_leaf(root, Expr::input(0, Sort::Int));
    return g;
}

SearchBudget call_budget(std::size_t max_solver_calls) {
    SearchBudget b{1, 100, 100};
    b.max_solver_calls = max_solver_calls;
    return b;
}

Contract plain_contract() {
    return Contract{{Sort::Int}, Sort::Int, {}, {}};
}

Contract post_contract() {
    return Contract{{Sort::Int}, Sort::Int, {}, Expr::literal(true)};
}

template<class First, class Second>
auto two_query_solver(First first, Second second, std::size_t& calls) {
    return [first = std::move(first), second = std::move(second),
            &calls](std::string_view query) mutable {
        ++calls;
        return calls == 1 ? first(query) : second(query);
    };
}

template<class Answer>
auto oracle_solver(Answer answer, std::size_t& calls) {
    return [answer = std::move(answer), &calls](std::string_view,
                                                std::span<const std::string>) mutable {
        ++calls;
        return answer();
    };
}

template<class First, class Second>
auto two_query_oracle(First first, Second second, std::size_t& calls) {
    return [first = std::move(first), second = std::move(second),
            &calls](std::string_view, std::span<const std::string>) mutable {
        ++calls;
        return calls == 1 ? first() : second();
    };
}
} // namespace

int main() {
    auto g = one_leaf();
    const HoleId root = 0;
    const auto x = Expr::input(0, Sort::Int);
    const auto one = Expr::literal(I{1});
    const auto partial = Expr::apply(Op::Add, {x, one});
    const auto plain = plain_contract();
    const auto with_post = post_contract();

    // A last permitted non-definitive query exhausts the call cap: Limit, not Unknown.
    std::size_t calls = 0;
    const auto capped_unknown = synthesize_symbolic_refinement(
        g, root, plain,
        [&](std::string_view) { ++calls; return SmtStatus::Unknown; }, call_budget(1));
    if (capped_unknown.status != SearchStatus::Limit || capped_unknown.term ||
        capped_unknown.solver_calls != 1 || calls != 1) return 1;

    // The same undecided answer with capacity remaining stays Unknown.
    calls = 0;
    const auto undecided = synthesize_symbolic_refinement(
        g, root, plain,
        [&](std::string_view) { ++calls; return SmtStatus::Unknown; }, call_budget(2));
    if (undecided.status != SearchStatus::Unknown || undecided.term ||
        undecided.solver_calls != 1 || calls != 1) return 2;

    // Definitive answers on the last permitted call are not converted into Limit.
    calls = 0;
    const auto found = synthesize_symbolic_refinement(
        g, root, plain,
        [&](std::string_view) { ++calls; return SmtStatus::Unsat; }, call_budget(1));
    if (found.status != SearchStatus::Found || !TermEqual{}(found.term, x) ||
        found.solver_calls != 1 || calls != 1) return 3;
    calls = 0;
    const auto refuted = synthesize_symbolic_refinement(
        g, root, plain,
        [&](std::string_view) { ++calls; return SmtStatus::Sat; }, call_budget(1));
    if (refuted.status != SearchStatus::Exhausted || refuted.term ||
        refuted.solver_calls != 1 || calls != 1) return 4;

    // A required second query that cannot start remains Limit.
    calls = 0;
    const auto missing_second = synthesize_symbolic_refinement(
        g, root, with_post,
        [&](std::string_view) { ++calls; return SmtStatus::Unsat; }, call_budget(1));
    if (missing_second.status != SearchStatus::Limit || missing_second.term ||
        missing_second.solver_calls != 1 || calls != 1) return 5;

    // A non-definitive second query on the last permitted call is also Limit.
    calls = 0;
    auto deferred_unknown = two_query_solver(
        [](std::string_view) { return SmtStatus::Unsat; },
        [](std::string_view) { return SmtStatus::Unknown; }, calls);
    const auto second_unknown = synthesize_symbolic_refinement(
        g, root, with_post, deferred_unknown, call_budget(2));
    if (second_unknown.status != SearchStatus::Limit || second_unknown.term ||
        second_unknown.solver_calls != 2 || calls != 2) return 6;

    // Definitive second-query answers keep their logical statuses at the cap.
    calls = 0;
    auto deferred_unsat = two_query_solver(
        [](std::string_view) { return SmtStatus::Unsat; },
        [](std::string_view) { return SmtStatus::Unsat; }, calls);
    const auto second_valid = synthesize_symbolic_refinement(
        g, root, with_post, deferred_unsat, call_budget(2));
    if (second_valid.status != SearchStatus::Found || !TermEqual{}(second_valid.term, x) ||
        second_valid.solver_calls != 2 || calls != 2) return 7;
    calls = 0;
    auto deferred_sat = two_query_solver(
        [](std::string_view) { return SmtStatus::Unsat; },
        [](std::string_view) { return SmtStatus::Sat; }, calls);
    const auto second_sat = synthesize_symbolic_refinement(
        g, root, with_post, deferred_sat, call_budget(2));
    if (second_sat.status != SearchStatus::Unknown || second_sat.term ||
        second_sat.solver_calls != 2 || calls != 2) return 8;
    calls = 0;
    auto deferred_room = two_query_solver(
        [](std::string_view) { return SmtStatus::Unsat; },
        [](std::string_view) { return SmtStatus::Unknown; }, calls);
    const auto second_with_room = synthesize_symbolic_refinement(
        g, root, with_post, deferred_room, call_budget(3));
    if (second_with_room.status != SearchStatus::Unknown || second_with_room.term ||
        second_with_room.solver_calls != 2 || calls != 2) return 9;

    // The symbolic oracle reports an exhausted cap as limited only for Unknown.
    calls = 0;
    auto capped_oracle = symbolic_reference_oracle(
        Signature{Sort::Int}, x,
        oracle_solver([] { return SmtModelAnswer{SmtStatus::Unknown}; }, calls),
        call_budget(1));
    const auto capped_answer = capped_oracle(x);
    if (capped_answer.status != Verification::Unknown || !capped_answer.limited ||
        capped_answer.counterexample || calls != 1) return 10;
    calls = 0;
    auto room_oracle = symbolic_reference_oracle(
        Signature{Sort::Int}, x,
        oracle_solver([] { return SmtModelAnswer{SmtStatus::Unknown}; }, calls),
        call_budget(2));
    const auto room_answer = room_oracle(x);
    if (room_answer.status != Verification::Unknown || room_answer.limited || calls != 1)
        return 11;
    calls = 0;
    auto final_unsat_oracle = symbolic_reference_oracle(
        Signature{Sort::Int}, x,
        oracle_solver([] { return SmtModelAnswer{SmtStatus::Unsat}; }, calls),
        call_budget(1));
    const auto final_valid = final_unsat_oracle(x);
    if (final_valid.status != Verification::Valid || final_valid.limited ||
        final_valid.counterexample || calls != 1) return 12;
    calls = 0;
    auto final_sat_oracle = symbolic_reference_oracle(
        Signature{Sort::Int}, Expr::literal(I{0}),
        oracle_solver([] { return SmtModelAnswer{SmtStatus::Sat, Inputs{I{1}}}; }, calls),
        call_budget(1));
    const auto final_counterexample = final_sat_oracle(x);
    if (final_counterexample.status != Verification::Counterexample ||
        final_counterexample.limited || !final_counterexample.counterexample ||
        calls != 1) return 13;

    // CEGIS stops with Limit when a fresh oracle exhausts its own call cap.
    calls = 0;
    auto cegis_capped = symbolic_reference_oracle(
        Signature{Sort::Int}, x,
        oracle_solver([] { return SmtModelAnswer{SmtStatus::Unknown}; }, calls),
        call_budget(1));
    const auto capped_cegis = cegis(g, root, {}, cegis_capped, call_budget(8));
    if (capped_cegis.search.status != SearchStatus::Limit || capped_cegis.search.term ||
        capped_cegis.oracle_calls != 1 || calls != 1) return 14;
    calls = 0;
    auto cegis_valid = symbolic_reference_oracle(
        Signature{Sort::Int}, x,
        oracle_solver([] { return SmtModelAnswer{SmtStatus::Unsat}; }, calls),
        call_budget(1));
    const auto valid_cegis = cegis(g, root, {}, cegis_valid, call_budget(8));
    if (valid_cegis.search.status != SearchStatus::Found ||
        !TermEqual{}(valid_cegis.search.term, x) || valid_cegis.oracle_calls != 1 ||
        calls != 1) return 15;

    // A partial reference's second definedness query follows the same rule.
    calls = 0;
    auto partial_unknown = symbolic_reference_oracle(
        Signature{Sort::Int}, partial,
        two_query_oracle(
            [] { return SmtModelAnswer{SmtStatus::Unsat}; },
            [] { return SmtModelAnswer{SmtStatus::Unknown}; }, calls),
        call_budget(2));
    const auto partial_limited = partial_unknown(partial);
    if (partial_limited.status != Verification::Unknown || !partial_limited.limited ||
        partial_limited.counterexample || calls != 2) return 16;
    calls = 0;
    auto partial_room = symbolic_reference_oracle(
        Signature{Sort::Int}, partial,
        two_query_oracle(
            [] { return SmtModelAnswer{SmtStatus::Unsat}; },
            [] { return SmtModelAnswer{SmtStatus::Unknown}; }, calls),
        call_budget(3));
    const auto partial_undecided = partial_room(partial);
    if (partial_undecided.status != Verification::Unknown || partial_undecided.limited ||
        calls != 2) return 17;
    calls = 0;
    auto partial_unsat = symbolic_reference_oracle(
        Signature{Sort::Int}, partial,
        two_query_oracle(
            [] { return SmtModelAnswer{SmtStatus::Unsat}; },
            [] { return SmtModelAnswer{SmtStatus::Unsat}; }, calls),
        call_budget(2));
    const auto partial_valid = partial_unsat(partial);
    if (partial_valid.status != Verification::Valid || partial_valid.limited || calls != 2)
        return 18;
    calls = 0;
    auto partial_sat = symbolic_reference_oracle(
        Signature{Sort::Int}, partial,
        two_query_oracle(
            [] { return SmtModelAnswer{SmtStatus::Unsat}; },
            [] { return SmtModelAnswer{SmtStatus::Sat}; }, calls),
        call_budget(2));
    const auto partial_undefined = partial_sat(partial);
    if (partial_undefined.status != Verification::Unknown || partial_undefined.limited ||
        calls != 2) return 19;

    return 0;
}
