#include "BottomUpEnumeration.hpp"
#include "CEGIS.hpp"
#include "SyGuS.hpp"

#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

using namespace libstone::firestone::synth;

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
    auto cost = [](int) noexcept { return std::size_t{1}; };
    auto expand = [](int) -> std::vector<int> { return {}; };
    auto accept = [](int) noexcept { return false; };
    const auto limited = enumeration::first(
        std::span<const int>(seeds.data(), seeds.size()), cost, expand, accept,
        Budget::bounded(0, 0, 0, 0, 0), Hash{}, Equal{});
    if (limited.status != SearchStatus::Limit) return 1;

    auto generate = [](std::span<const int>) -> std::vector<int> { return {}; };
    auto oracle = [](int) -> cegis::OracleAnswer<int> {
        return cegis::OracleAnswer<int>{Verification::Undecided, std::nullopt, ""};
    };
    const auto exhausted = cegis::solve<int, int>(generate, oracle,
        Budget::bounded(20, 20, 2, 20, 5), Hash{}, Equal{}, Hash{}, Equal{});
    if (exhausted.status != SearchStatus::Exhausted) return 2;

    auto decode = [](const std::string&) -> std::optional<int> { return 1; };
    auto validate = [](int) noexcept { return Verification::Accepted; };
    const Provenance provenance{};
    const auto fail = sygus_wire::accept<int>("fail", decode, validate,
        Budget::bounded(20, 20, 2, 20, 0), provenance);
    const auto infeasible = sygus_wire::accept<int>("infeasible", decode, validate,
        Budget::bounded(20, 20, 2, 20, 0), provenance);
    if (fail.status != SearchStatus::Unknown ||
        infeasible.status != SearchStatus::Unknown) return 3;

    return status_name(SmtStatus::TransportFailure) == "transport-failure" &&
           is_inconclusive(SearchStatus::Unknown) ? 0 : 4;
}
