#include "HoleTypes.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::grammar;

namespace {
struct TypeOf {
    int operator()(int) const noexcept { return 0; }
};
struct TypeEqual {
    bool operator()(int a, int b) const noexcept { return a == b; }
};
} // namespace

int main() {
    Grammar<int, int, TypeOf, TypeEqual> grammar(TypeOf{}, TypeEqual{}, 3);
    const auto a = grammar.add_hole(0);
    const auto b = grammar.add_hole(0);
    const auto c = grammar.add_hole(0);
    auto build = [](std::span<const int> children) -> int {
        return children.empty() ? 0 : children.front();
    };
    grammar.add_production(a, {}, [](int value) -> std::optional<std::vector<int>> {
        return value == 1 ? std::optional<std::vector<int>>{std::vector<int>{}}
                          : std::nullopt;
    }, build);
    grammar.add_production(b, {}, [](int value) -> std::optional<std::vector<int>> {
        return value == 2 ? std::optional<std::vector<int>>{std::vector<int>{}}
                          : std::nullopt;
    }, build);
    grammar.add_production(c, {a, b}, [](int value) -> std::optional<std::vector<int>> {
        return value == 3 ? std::optional<std::vector<int>>{std::vector<int>{1, 2}}
                          : std::nullopt;
    }, build);

    auto split = [](int) -> std::optional<std::vector<int>> { return std::nullopt; };
    Grammar<int, int, TypeOf, TypeEqual> cycle(TypeOf{}, TypeEqual{}, 3);
    cycle.add_hole(0); cycle.add_hole(0); cycle.add_hole(0);
    cycle.add_production(a, {b, b}, split, build);
    cycle.add_production(b, {a}, split, build);
    if (cycle.productive_holes() != std::vector<bool>({false, false, false})) return 1;
    cycle.add_production(b, {}, split, build);
    if (cycle.productive_holes() != std::vector<bool>({true, true, false})) return 1;

    const auto root = derives(grammar, c, 3, 2);
    const auto leaf = derives(grammar, a, 1, 1);
    const auto wrong = derives(grammar, a, 2, 1);
    const auto too_shallow = derives(grammar, c, 3, 0);
    return root.status == Verification::Accepted &&
           leaf.status == Verification::Accepted &&
           wrong.status == Verification::Refuted &&
           too_shallow.status == Verification::Refuted &&
           grammar.productions(c).size() == 1 &&
           grammar.hole_count() == 3 ? 0 : 1;
}
