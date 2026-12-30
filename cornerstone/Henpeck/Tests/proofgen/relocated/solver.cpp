#include <smtlib2/arithmetic.hpp>
#include <Algorithms/CDCL/CDCL.hpp>
#include <Algorithms/Tactics.hpp>
#include <Core/Session.hpp>
#include <type_traits>

namespace sat = henpeck::algorithms::cdcl;
static_assert(std::is_same_v<smtlib2::Integer, Firestone::proof::Integer>);

int main() {
    henpeck::Session session;
    henpeck::algorithms::register_tactics(session);

    const Firestone::proof::CNF contradictory{{1}, {-1}};
    const auto proof = sat::solve(contradictory, 1);
    if (proof.verdict != sat::Verdict::Unsatisfiable ||
        !sat::verify_refutation(contradictory, 1, proof.additions))
        return 1;

    const Firestone::proof::CNF satisfiable{{-1, 2}, {1}};
    const auto model = sat::solve(satisfiable, 2);
    if (model.verdict != sat::Verdict::Satisfiable ||
        !sat::verify_model(satisfiable, 2, model.model))
        return 2;
}
