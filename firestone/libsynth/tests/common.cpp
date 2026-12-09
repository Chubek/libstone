#include "common.hpp"

#include <cstddef>
#include <functional>
#include <optional>

using namespace libstone::firestone::synth;

namespace {
struct Value { int number; };
struct Hash {
    std::size_t operator()(const Value& value) const noexcept {
        return std::hash<int>{}(value.number);
    }
};
struct Equal {
    bool operator()(const Value& a, const Value& b) const noexcept {
        return a.number == b.number;
    }
};
} // namespace

int main() {
    auto meter = make_meter(Budget::bounded(2, 2, 2, 2, 0));
    if (!meter.consume(Tick::Step, 1) || !meter.consume(Tick::Candidate, 2)) return 1;
    if (meter.consume(Tick::Work, 3) || meter.status() != SearchStatus::Limit) return 2;

    CandidateSet<Value, Hash, Equal> values(Hash{}, Equal{});
    if (!values.insert(Value{1}) || values.insert(Value{1}) ||
        !values.contains(Value{1}) || values.size() != 1) return 3;

    if (status_name(SearchStatus::Limit) != "limit" ||
        evidence_name(Evidence::Bounded) != "bounded" ||
        combine_search(SearchStatus::Found, SearchStatus::Limit) != SearchStatus::Limit)
        return 4;

    const auto partial = make_outcome(meter, std::optional<int>{7},
                                      Evidence::Bounded, "partial");
    const auto empty = make_empty_outcome<int>(meter, Evidence::None, "empty");
    return partial.status == SearchStatus::Limit && partial.candidate &&
           *partial.candidate == 7 && !empty.candidate ? 0 : 5;
}
