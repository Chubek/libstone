#include "InductiveSynth.hpp"

#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::induction;

int main() {
    const std::vector<int> candidates{1, 2, 3};
    const std::vector<int> one{2};
    const std::vector<int> undecided{2, -1};
    auto agrees = [](int candidate, int row) noexcept {
        if (row < 0) return Verification::Undecided;
        return candidate == row ? Verification::Accepted : Verification::Refuted;
    };
    const auto budget = Budget::bounded(20, 20, 2, 20, 0);

    const auto found = find(std::span<const int>(candidates.data(), candidates.size()),
                            std::span<const int>(one.data(), one.size()), agrees, budget);
    if (found.status != SearchStatus::Found || !found.candidate ||
        *found.candidate != 2) return 1;

    const auto accepted = validate(2, std::span<const int>(one.data(), one.size()),
                                   agrees, budget);
    const auto refuted = validate(2, std::span<const int>(candidates.data(), candidates.size()),
                                  agrees, budget);
    if (accepted.status != Verification::Accepted ||
        refuted.status != Verification::Refuted) return 2;

    const auto unknown = find(std::span<const int>(candidates.data(), candidates.size()),
                              std::span<const int>(undecided.data(), undecided.size()),
                              agrees, budget);
    return unknown.status == SearchStatus::Unknown ? 0 : 3;
}
