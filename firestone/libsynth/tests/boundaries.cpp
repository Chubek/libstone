#include "RefinementCalc.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::refine;

int main() {
    const std::vector<int> states{0, 1, 2};
    auto check = [](int candidate, int state) noexcept {
        if (state == candidate) return Verification::Refuted;
        return state < candidate ? Verification::Accepted : Verification::Undecided;
    };
    const auto budget = Budget::bounded(30, 30, 4, 30, 0);
    const auto verified = verify<int, int>(std::span<const int>(states.data(), states.size()),
                                           2, check, budget);
    if (verified.status != Verification::Refuted || !verified.witness ||
        *verified.witness != 2) return 1;

    std::array<std::vector<int>, 2> domains{
        std::vector<int>{1, 2}, std::vector<int>{3, 4}};
    auto make_row = [](std::span<const int> values) {
        return std::vector<int>(values.begin(), values.end());
    };
    const auto product = cartesian<std::vector<int>, int>(
        std::span<const std::vector<int>>(domains.data(), domains.size()),
        make_row, budget);
    if (product.status != SearchStatus::Exhausted || !product.candidate ||
        product.candidate->size() != 4) return 2;

    std::array<std::vector<int>, 2> empty{
        std::vector<int>{1}, std::vector<int>{}};
    const auto no_rows = cartesian<std::vector<int>, int>(
        std::span<const std::vector<int>>(empty.data(), empty.size()),
        make_row, budget);
    if (no_rows.status != SearchStatus::Exhausted || !no_rows.candidate ||
        !no_rows.candidate->empty()) return 3;

    const auto limited = cartesian<std::vector<int>, int>(
        std::span<const std::vector<int>>(domains.data(), domains.size()),
        make_row, Budget::bounded(0, 0, 0, 0, 0));
    return limited.status == SearchStatus::Limit ? 0 : 4;
}
