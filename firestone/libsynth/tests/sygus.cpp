#include "SyGuS.hpp"

#include <optional>
#include <string>
#include <string_view>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::sygus_wire;

int main() {
    Request request{"2.1", "LIA", "grammars",
                    "(declare-var x Int)", "(synth-fun target ((x Int)) Int)",
                    "(constraint (= (target x) x))", "", ""};
    const auto script = render(request);
    if (script.find("(set-logic LIA)") == std::string::npos ||
        script.find("(check-synth)") == std::string::npos) return 1;

    const Provenance provenance{};
    const auto solution = classify("((define-fun target () Int 1))\n", "", provenance);
    if (solution.status != SynthesisReply::Solution ||
        solution.definitions.size() != 1) return 2;
    if (classify("infeasible", "", provenance).status !=
        SynthesisReply::ClaimedInfeasible) return 3;
    if (classify("fail", "", provenance).status != SynthesisReply::Fail) return 4;
    if (classify("", "", provenance).status != SynthesisReply::TransportFailure)
        return 5;

    auto decode = [](const std::string&) -> std::optional<int> { return 7; };
    auto validate = [](int) noexcept { return Verification::Accepted; };
    const auto accepted = accept<int>("((define-fun target () Int 1))", decode,
        validate, Budget::bounded(20, 20, 2, 20, 0), provenance);
    if (accepted.status != SearchStatus::Found || !accepted.candidate ||
        *accepted.candidate != 7) return 6;

    const auto infeasible = accept<int>("infeasible", decode, validate,
        Budget::bounded(20, 20, 2, 20, 0), provenance);
    const auto failed = accept<int>("fail", decode, validate,
        Budget::bounded(20, 20, 2, 20, 0), provenance);
    return infeasible.status == SearchStatus::Unknown &&
           failed.status == SearchStatus::Unknown ? 0 : 7;
}
