#include "ProgramRepair.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::repair;

namespace {
struct Hash {
    std::size_t operator()(int value) const noexcept {
        return std::hash<int>{}(value);
    }
};
struct Equal {
    bool operator()(int a, int b) const noexcept { return a == b; }
};
} // namespace

int main() {
    const int original = 1;
    const std::vector<int> patches{0, 1, 2};
    auto apply = [](int value, int patch) -> std::optional<int> {
        return value + patch;
    };
    auto validate = [](int value) noexcept {
        return value == 3 ? Verification::Accepted : Verification::Refuted;
    };
    auto cost = [](int) noexcept { return std::size_t{1}; };

    const auto repaired = first<int, int>(original,
        std::span<const int>(patches.data(), patches.size()), apply, validate, cost,
        Budget::bounded(20, 20, 2, 20, 0), Hash{}, Equal{});
    if (repaired.status != SearchStatus::Found || !repaired.candidate ||
        *repaired.candidate != 3 || original != 1) return 1;

    const auto limited = first<int, int>(original,
        std::span<const int>(patches.data(), patches.size()), apply, validate, cost,
        Budget::bounded(0, 0, 0, 0, 0), Hash{}, Equal{});
    return limited.status == SearchStatus::Limit ? 0 : 2;
}
