#ifndef FIRESTONE_LIBSYNTH_PROOF_EXTRACTION_HPP
#define FIRESTONE_LIBSYNTH_PROOF_EXTRACTION_HPP

// Replay of caller-owned derivation steps. A checked replay is evidence for
// exactly the declared claim, checker and assumptions; it is not a universal
// semantic-equivalence proof.

#include "common.hpp"

#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace libstone::firestone::synth::proof {

template<class State, class Step, class Apply>
Check<State> replay(const State& initial, std::span<const Step> steps,
                    Apply apply, Budget budget) {
    auto meter = make_meter(budget);
    State state = initial;
    for (const auto& step : steps) {
        if (!meter.consume(Tick::Step, 1))
            return make_check<State>(Verification::Limit, std::nullopt, meter.trace(),
                                     Evidence::None, "replay step budget reached");
        auto next = apply(state, step);
        if (!next)
            return make_check<State>(Verification::Refuted, std::nullopt, meter.trace(),
                                     Evidence::None, "derivation step rejected");
        state = std::move(*next);
    }
    return make_check<State>(Verification::Accepted,
                             std::optional<State>{std::move(state)}, meter.trace(),
                             Evidence::CheckedCertificate, "derivation replay checked");
}

template<class State, class Step, class Apply, class Serialize>
Check<Certificate> certify(std::string format, std::string checker,
                           std::string claim, const State& initial,
                           std::span<const Step> steps, Apply apply,
                           Serialize serialize, Budget budget) {
    auto meter = make_meter(budget);
    if (format.empty() || checker.empty() || claim.empty())
        return make_check<Certificate>(Verification::Error, std::nullopt, {},
                                       Evidence::None, "certificate scope is incomplete");
    State state = initial;
    std::string payload;
    for (const auto& step : steps) {
        if (!meter.consume(Tick::Step, 1))
            return make_check<Certificate>(Verification::Limit, std::nullopt,
                                           meter.trace(), Evidence::None,
                                           "certification step budget reached");
        auto next = apply(state, step);
        if (!next)
            return make_check<Certificate>(Verification::Refuted, std::nullopt,
                                           meter.trace(), Evidence::None,
                                           "certification step rejected");
        state = std::move(*next);
        payload += serialize(step);
        payload += '\n';
    }
    Certificate certificate = make_certificate(std::move(format), std::move(checker),
                                               std::move(claim), std::move(payload), {});
    return make_check<Certificate>(Verification::Accepted,
                                   std::optional<Certificate>{std::move(certificate)},
                                   meter.trace(), Evidence::CheckedCertificate,
                                   "certificate replay checked");
}

} // namespace libstone::firestone::synth::proof
#endif // FIRESTONE_LIBSYNTH_PROOF_EXTRACTION_HPP
