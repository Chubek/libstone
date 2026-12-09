#ifndef FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP
#define FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP

// Cost-ordered bounded frontier search. There is no built-in grammar,
// evaluator, cost model, identity relation or renderer.

#include "common.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::enumeration {

namespace detail {
template<class Candidate, class Cost>
void order(std::vector<Candidate>& frontier, Cost& cost) {
    std::stable_sort(frontier.begin(), frontier.end(),
                     [&](const Candidate& a, const Candidate& b) {
                         return cost(a) < cost(b);
                     });
}
} // namespace detail

template<class Candidate, class Cost, class Expand, class Accept,
         class Hash, class Equal>
Outcome<Candidate> first(std::span<const Candidate> seeds, Cost cost,
                         Expand expand, Accept accept, Budget budget,
                         Hash hash, Equal equal) {
    auto meter = make_meter(budget);
    CandidateSet<Candidate, Hash, Equal> seen(hash, equal);
    std::vector<Candidate> frontier;

    for (const auto& seed : seeds) {
        if (!meter.consume(Tick::Candidate, cost(seed)))
            return make_empty_outcome<Candidate>(meter, Evidence::None,
                                                 "seed candidate budget reached");
        if (seen.insert(seed)) frontier.push_back(seed);
    }
    detail::order(frontier, cost);

    while (!frontier.empty()) {
        if (!meter.consume(Tick::Step, 1))
            return make_empty_outcome<Candidate>(meter, Evidence::None,
                                                 "enumeration step budget reached");
        Candidate current = std::move(frontier.front());
        frontier.erase(frontier.begin());
        if (accept(current)) {
            meter.mark_found();
            return make_outcome(meter, std::optional<Candidate>{std::move(current)},
                                Evidence::Bounded, "candidate accepted");
        }
        auto successors = expand(current);
        if (!meter.consume(Tick::Work, successors.size()))
            return make_empty_outcome<Candidate>(meter, Evidence::None,
                                                 "enumeration work budget reached");
        for (auto& successor : successors) {
            if (!meter.consume(Tick::Candidate, cost(successor)))
                return make_empty_outcome<Candidate>(meter, Evidence::None,
                                                     "candidate budget reached");
            if (seen.insert(successor)) frontier.push_back(std::move(successor));
        }
        detail::order(frontier, cost);
    }
    return make_empty_outcome<Candidate>(meter, Evidence::None,
                                         "finite frontier exhausted");
}

template<class Candidate, class Cost, class Expand, class Hash, class Equal>
Outcome<std::vector<Candidate>> collect(std::span<const Candidate> seeds,
                                        Cost cost, Expand expand,
                                        Budget budget, Hash hash, Equal equal) {
    auto meter = make_meter(budget);
    CandidateSet<Candidate, Hash, Equal> seen(hash, equal);
    std::vector<Candidate> frontier;
    std::vector<Candidate> collected;

    for (const auto& seed : seeds) {
        if (!meter.consume(Tick::Candidate, cost(seed)))
            return Outcome<std::vector<Candidate>>{meter.status(),
                std::optional<std::vector<Candidate>>{std::move(collected)}, meter.trace(),
                Evidence::Bounded, "seed candidate budget reached"};
        if (seen.insert(seed)) frontier.push_back(seed);
    }
    detail::order(frontier, cost);

    while (!frontier.empty()) {
        if (!meter.consume(Tick::Step, 1))
            return Outcome<std::vector<Candidate>>{meter.status(),
                std::optional<std::vector<Candidate>>{std::move(collected)}, meter.trace(),
                Evidence::Bounded, "enumeration step budget reached"};
        Candidate current = std::move(frontier.front());
        frontier.erase(frontier.begin());
        collected.push_back(current);
        auto successors = expand(current);
        if (!meter.consume(Tick::Work, successors.size()))
            return Outcome<std::vector<Candidate>>{meter.status(),
                std::optional<std::vector<Candidate>>{std::move(collected)}, meter.trace(),
                Evidence::Bounded, "enumeration work budget reached"};
        for (auto& successor : successors) {
            if (!meter.consume(Tick::Candidate, cost(successor)))
                return Outcome<std::vector<Candidate>>{meter.status(),
                    std::optional<std::vector<Candidate>>{std::move(collected)}, meter.trace(),
                    Evidence::Bounded, "candidate budget reached"};
            if (seen.insert(successor)) frontier.push_back(std::move(successor));
        }
        detail::order(frontier, cost);
    }
    return Outcome<std::vector<Candidate>>{meter.status(),
        std::optional<std::vector<Candidate>>{std::move(collected)}, meter.trace(),
        Evidence::Bounded, "finite frontier exhausted"};
}

} // namespace libstone::firestone::synth::enumeration
#endif // FIRESTONE_LIBSYNTH_BOTTOM_UP_ENUMERATION_HPP
