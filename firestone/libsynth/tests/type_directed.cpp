#include "TypeDirectedSynthesis.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::goal;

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
    auto expand = [](int state) -> std::vector<Step<int, int>> {
        if (state >= 3) return {};
        std::vector<Step<int, int>> steps;
        steps.push_back(Step<int, int>{state + 1, std::nullopt, 1});
        steps.push_back(Step<int, int>{state + 1, std::optional<int>{state + 1}, 1});
        return steps;
    };
    auto accept = [](int candidate) noexcept { return candidate == 2; };
    const auto budget = Budget::bounded(30, 30, 4, 30, 0);

    const auto found = solve<int, int>(0, expand, accept, budget,
                                       Hash{}, Equal{}, Hash{}, Equal{});
    if (found.status != SearchStatus::Found || !found.candidate ||
        *found.candidate != 2) return 1;

    const auto limited = solve<int, int>(0, expand, accept,
                                         Budget::bounded(0, 0, 0, 0, 0),
                                         Hash{}, Equal{}, Hash{}, Equal{});
    return limited.status == SearchStatus::Limit ? 0 : 2;
}
