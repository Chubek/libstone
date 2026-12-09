#include "SmtTypes.hpp"
#include "SymbolicRefinement.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::smt_wire;
using namespace libstone::firestone::synth::symbolic;

int main() {
    const Provenance provenance{};
    const auto sat = classify("sat\n((x 7))\n", "", provenance);
    if (sat.status != SmtStatus::Sat || sat.model.size() != 1 ||
        sat.model_complete) return 1;
    if (classify("unknown", "", provenance).status != SmtStatus::Unknown) return 2;
    if (classify("(error \"bad\")", "", provenance).status != SmtStatus::Error) return 3;
    if (classify("", "", provenance).status != SmtStatus::ParseError) return 4;
    if (parse_model("((x 7))").size() != 1) return 5;

    auto build_query = [](int) { return Query{"script", {"x"}}; };
    auto decode = [](const SmtResponse&) -> std::optional<int> { return 1; };
    auto replay = [](int, int) noexcept { return Verification::Refuted; };
    const auto budget = Budget::bounded(20, 20, 2, 20, 10);

    SmtResponse response{SmtStatus::Sat, {SmtBinding{"x", "1"}}, true,
                         "sat", "", "", provenance};
    auto transport = [&](std::string_view, std::span<const std::string>) {
        return response;
    };
    const auto good = verify<int, int>(1, build_query, transport, decode, replay,
                                       budget, provenance);
    if (good.status != Verification::Refuted) return 6;

    response = make_smt_response(SmtStatus::Unsupported, "unsupported", "", provenance);
    const auto unsupported = verify<int, int>(1, build_query, transport, decode,
                                              replay, budget, provenance);
    if (unsupported.status != Verification::Unsupported) return 7;

    response = make_smt_response(SmtStatus::ParseError, "bad", "", provenance);
    const auto malformed = verify<int, int>(1, build_query, transport, decode,
                                            replay, budget, provenance);
    return malformed.status == Verification::Error ? 0 : 8;
}
