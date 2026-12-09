#include "CEGIS.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace libstone::firestone::synth;
using namespace libstone::firestone::synth::cegis;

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
    auto generate = [](std::span<const int>) -> std::vector<int> {
        return {0, 1, 2, 3};
    };
    auto oracle = [](int candidate) -> OracleAnswer<int> {
        if (candidate == 2)
            return OracleAnswer<int>{Verification::Accepted, std::nullopt, "accepted"};
        return OracleAnswer<int>{Verification::Refuted,
                                  std::optional<int>{candidate + 1}, "witness"};
    };
    const auto found = solve<int, int>(generate, oracle,
        Budget::bounded(20, 20, 2, 20, 10), Hash{}, Equal{}, Hash{}, Equal{});
    if (found.status != SearchStatus::Found || !found.candidate ||
        *found.candidate != 2) return 1;

    auto undecided = [](std::span<const int>) -> std::vector<int> { return {0}; };
    auto unknown_oracle = [](int) -> OracleAnswer<int> {
        return OracleAnswer<int>{Verification::Undecided, std::nullopt, "unknown"};
    };
    const auto unknown = solve<int, int>(undecided, unknown_oracle,
        Budget::bounded(20, 20, 2, 20, 10), Hash{}, Equal{}, Hash{}, Equal{});
    return unknown.status == SearchStatus::Unknown ? 0 : 2;
}
