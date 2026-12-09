// Installed-package smoke test: combine individual LibSynth headers with a
// caller-defined candidate, identity relation, cost, expansion and verifier.
// The library supplies no object language, evaluator or renderer.
#include "common.hpp"
#include "BottomUpEnumeration.hpp"
#include "InductiveSynth.hpp"

#include <array>
#include <cstddef>
#include <functional>
#include <span>
#include <vector>

namespace {
using namespace libstone::firestone::synth;

struct Candidate {
    int value;
};

struct Example {
    int expected;
};

struct CandidateHash {
    std::size_t operator()(const Candidate& c) const noexcept {
        return std::hash<int>{}(c.value);
    }
};

struct CandidateEqual {
    bool operator()(const Candidate& a, const Candidate& b) const noexcept {
        return a.value == b.value;
    }
};

// All semantics below belong to this consumer, not to LibSynth.
constexpr auto cost = [](const Candidate&) noexcept { return std::size_t{1}; };
constexpr auto expand = [](const Candidate& c) {
    return std::vector<Candidate>{{c.value + 1}};
};
constexpr auto accept = [](const Candidate& c) noexcept {
    return c.value == 2;
};
constexpr auto agrees = [](const Candidate& c, const Example& row) noexcept {
    return c.value == row.expected ? Verification::Accepted : Verification::Refuted;
};
} // namespace

int main() {
    const std::array<Candidate, 1> seeds{{{0}}};
    const std::array<Example, 1> examples{{{2}}};
    const auto search_budget = Budget::bounded(8, 8, 4, 8, 0);
    const auto validation_budget = Budget::bounded(4, 4, 4, 4, 0);

    const auto found = enumeration::first(
        std::span<const Candidate>(seeds.data(), seeds.size()),
        cost, expand, accept, search_budget, CandidateHash{}, CandidateEqual{});
    if (!is_success(found.status) || !found.candidate ||
        found.candidate->value != 2) {
        return 1;
    }

    const auto checked = induction::validate(
        *found.candidate,
        std::span<const Example>(examples.data(), examples.size()),
        agrees, validation_budget);
    return checked.status == Verification::Accepted &&
           checked.evidence == Evidence::Bounded ? 0 : 1;
}
