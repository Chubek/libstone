#include "VersionSpaceAlgebra.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::vsa;

namespace {
struct Hash {
    std::size_t operator()(int value) const noexcept {
        return std::hash<int>{}(value);
    }
};
struct Equal {
    bool operator()(int a, int b) const noexcept { return a == b; }
};
using IntSpace = vsa::Space<int, Hash, Equal>;
} // namespace

int main() {
    IntSpace a(Hash{}, Equal{}), b(Hash{}, Equal{});
    a.insert(1); a.insert(2);
    b.insert(2); b.insert(3);
    if (a.unite(b).size() != 3 || a.intersect(b).size() != 1 ||
        a.subtract(b).size() != 1) return 1;
    if (a.filter([](int value) { return value == 2; }).size() != 1) return 2;

    std::array<IntSpace, 2> operands{a, IntSpace(Hash{}, Equal{})};
    operands[1].insert(10); operands[1].insert(20);
    auto build = [](std::span<const int> values) -> std::optional<int> {
        int sum = 0;
        for (const auto value : values) sum += value;
        return sum;
    };
    const auto joined = join<int, Hash, Equal>(
        std::span<const IntSpace>(operands.data(), operands.size()), build,
        Budget::bounded(50, 50, 4, 50, 0), Hash{}, Equal{});
    if (joined.status != SearchStatus::Exhausted || !joined.candidate ||
        joined.candidate->size() != 4) return 3;

    const auto limited = join<int, Hash, Equal>(
        std::span<const IntSpace>(operands.data(), operands.size()), build,
        Budget::bounded(1, 1, 1, 1, 0), Hash{}, Equal{});
    return limited.status == SearchStatus::Limit ? 0 : 4;
}
