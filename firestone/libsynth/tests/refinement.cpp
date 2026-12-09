#include "SymbolicRefinement.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::symbolic;

int main() {
    Provenance provenance{};
    provenance.transport = "fake";
    provenance.format = "SMT-LIB";
    provenance.logic = "QF_BV";

    auto build_query = [](int candidate) {
        return Query{"candidate=" + std::to_string(candidate), {"x"}};
    };
    auto decode = [](const SmtResponse& response) -> std::optional<int> {
        return response.model.empty() ? std::nullopt : std::optional<int>{7};
    };
    auto replay = [](int, int) noexcept { return Verification::Refuted; };

    SmtResponse sat{SmtStatus::Sat, {SmtBinding{"x", "7"}}, true,
                    "sat", "", "", provenance};
    auto sat_transport = [&](std::string_view, std::span<const std::string>) {
        return sat;
    };
    const auto refuted = verify<int, int>(1, build_query, sat_transport, decode,
        replay, Budget::bounded(20, 20, 2, 20, 5), provenance);
    if (refuted.status != Verification::Refuted || !refuted.witness ||
        *refuted.witness != 7 || refuted.evidence != Evidence::Bounded) return 1;

    const SmtResponse unsat = make_smt_response(SmtStatus::Unsat, "unsat", "", provenance);
    auto unsat_transport = [&](std::string_view, std::span<const std::string>) {
        return unsat;
    };
    const auto accepted = verify<int, int>(1, build_query, unsat_transport, decode,
        replay, Budget::bounded(20, 20, 2, 20, 5), provenance);
    if (accepted.status != Verification::Accepted ||
        accepted.evidence != Evidence::SolverClaim) return 2;

    const SmtResponse unknown = make_smt_response(SmtStatus::Unknown, "unknown", "", provenance);
    auto unknown_transport = [&](std::string_view, std::span<const std::string>) {
        return unknown;
    };
    const auto undecided = verify<int, int>(1, build_query, unknown_transport, decode,
        replay, Budget::bounded(20, 20, 2, 20, 5), provenance);
    if (undecided.status != Verification::Undecided) return 3;

    SmtResponse incomplete{SmtStatus::Sat, {}, false, "sat", "", "", provenance};
    auto incomplete_transport = [&](std::string_view, std::span<const std::string>) {
        return incomplete;
    };
    const auto error = verify<int, int>(1, build_query, incomplete_transport, decode,
        replay, Budget::bounded(20, 20, 2, 20, 5), provenance);
    return error.status == Verification::Error ? 0 : 4;
}
