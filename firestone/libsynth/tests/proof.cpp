#include "ProofExtraction.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::proof;

int main() {
    const std::vector<int> steps{1, 2, 3};
    const std::span<const int> view(steps.data(), steps.size());
    const auto budget = Budget::bounded(10, 10, 8, 10, 0);
    auto apply = [](int state, int step) -> std::optional<int> {
        return step < 0 ? std::nullopt : std::optional<int>{state + step};
    };
    auto serialize = [](int step) { return std::to_string(step); };

    const auto replayed = replay(0, view, apply, budget);
    if (replayed.status != Verification::Accepted || !replayed.witness ||
        *replayed.witness != 6 || replayed.evidence != Evidence::CheckedCertificate)
        return 1;

    const auto certificate = certify("steps", "replay", "sum", 0, view,
                                     apply, serialize, budget);
    if (certificate.status != Verification::Accepted || !certificate.witness ||
        certificate.witness->payload.empty() ||
        certificate.witness->checker != "replay") return 2;

    const std::vector<int> bad{1, -1};
    const auto rejected = replay(0, std::span<const int>(bad.data(), bad.size()),
                                 apply, budget);
    return rejected.status == Verification::Refuted ? 0 : 3;
}
