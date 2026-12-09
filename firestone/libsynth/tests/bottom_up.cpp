#include "BottomUpEnumeration.hpp"

#include <cstddef>
#include <functional>
#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::enumeration;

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
    const std::vector<int> seeds{0};
    const std::span<const int> seed_view(seeds.data(), seeds.size());
    auto cost = [](int) noexcept { return std::size_t{1}; };
    auto expand = [](int value) -> std::vector<int> {
        return value < 2 ? std::vector<int>{value + 1} : std::vector<int>{};
    };
    auto accept = [](int value) noexcept { return value == 2; };
    const auto budget = Budget::bounded(10, 10, 2, 10, 0);

    const auto found = first(seed_view, cost, expand, accept, budget, Hash{}, Equal{});
    if (found.status != SearchStatus::Found || !found.candidate ||
        *found.candidate != 2) return 1;

    const auto collected = collect(seed_view, cost, expand, budget, Hash{}, Equal{});
    if (collected.status != SearchStatus::Exhausted || !collected.candidate ||
        collected.candidate->size() != 3 || collected.candidate->back() != 2) return 2;

    const auto limited = first(seed_view, cost, expand, accept,
                               Budget::bounded(0, 0, 0, 0, 0), Hash{}, Equal{});
    return limited.status == SearchStatus::Limit ? 0 : 3;
}
