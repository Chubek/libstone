#include "DecisionTree.hpp"

#include <cstddef>
#include <functional>
#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::tree;

namespace {
struct Row {
    bool a;
    bool b;
    bool label;
};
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
    const std::vector<Row> rows{
        {false, false, true}, {false, true, false},
        {true, false, true}, {true, true, true}};
    const std::vector<int> predicates{0, 1};
    const std::vector<int> leaves{0, 1};
    auto holds = [](int predicate, const Row& row) noexcept {
        return predicate == 0 ? row.a : row.b;
    };
    auto agrees = [](int leaf, const Row& row) noexcept {
        return leaf == static_cast<int>(row.label);
    };
    auto leaf_candidate = [](int leaf) noexcept { return leaf; };
    auto branch = [](int predicate, int left, int right) noexcept {
        return 100 + predicate * 10 + left + right;
    };
    auto cost = [](int) noexcept { return std::size_t{1}; };

    const auto learned = induce<int>(
        std::span<const Row>(rows.data(), rows.size()),
        std::span<const int>(predicates.data(), predicates.size()),
        std::span<const int>(leaves.data(), leaves.size()),
        holds, agrees, leaf_candidate, branch, cost,
        Budget::bounded(50, 50, 4, 50, 0), Hash{}, Equal{});
    if (learned.status != SearchStatus::Found || !learned.candidate ||
        learned.evidence != Evidence::Bounded) return 1;

    const auto limited = induce<int>(
        std::span<const Row>(rows.data(), rows.size()),
        std::span<const int>(predicates.data(), predicates.size()),
        std::span<const int>(leaves.data(), leaves.size()),
        holds, agrees, leaf_candidate, branch, cost,
        Budget::bounded(0, 0, 0, 0, 0), Hash{}, Equal{});
    return limited.status == SearchStatus::Limit ? 0 : 2;
}
