#ifndef FIRESTONE_LIBSYNTH_CEGIS_HPP
#define FIRESTONE_LIBSYNTH_CEGIS_HPP
#include "InductiveSynth.hpp"
#include "RefinementCalc.hpp"

namespace libstone::firestone::synth {

struct OracleAnswer {
    Verification status;
    std::optional<Example> counterexample;
    bool limited = false; // Oracle resource exhaustion, not a logical answer.
};
struct CegisResult {
    SearchResult search;
    std::size_t oracle_calls = 0;
    std::vector<Example> counterexamples;
};

// The oracle is trusted to determine validity. Unknown is never promoted to Found.
template<class Oracle>
CegisResult cegis(const Grammar& g, HoleId root, std::span<const Example> seed,
                  Oracle&& oracle, SearchBudget budget = {}, std::size_t oracle_budget = 256,
                  Strategy strategy = Strategy::BottomUp) {
    validate_examples(g, root, seed);
    detail::validate_budget(budget);
    detail::validate_strategy(strategy);
    CegisResult out;
    std::map<Inputs, Value> known;
    for (const auto& e : seed) {
        auto [it, fresh] = known.emplace(e.inputs, e.output);
        if (!fresh && it->second != e.output) return out;
    }
    std::vector<Term> undecided;
    bool limited = false;
    auto report = enumerate_candidates(g, root, budget, strategy, [&](const Term& term) {
        if (!agrees_all(term, seed) || !agrees_all(term, out.counterexamples)) return false;
        if (out.oracle_calls == oracle_budget) { limited = true; return true; }
        ++out.oracle_calls;
        auto reply = oracle(term);
        if (reply.limited) {
            if (reply.status != Verification::Unknown || reply.counterexample)
                throw std::invalid_argument("invalid limited oracle answer");
            limited = true;
            return true;
        }
        if (reply.status != Verification::Counterexample) {
            if (reply.counterexample) throw std::invalid_argument("unexpected oracle witness");
            if (reply.status == Verification::Valid) { out.search.term = term; return true; }
            if (reply.status != Verification::Unknown) throw std::invalid_argument("invalid oracle status");
            undecided.push_back(term);
            return false;
        }
        if (!reply.counterexample) throw std::invalid_argument("oracle did not supply a witness");
        const auto& e = *reply.counterexample;
        validate_examples(g, root, std::span<const Example>(&e, 1));
        if (agrees(term, e)) throw std::invalid_argument("oracle witness does not refute candidate");
        auto [it, fresh] = known.emplace(e.inputs, e.output);
        if (!fresh && it->second != e.output) throw std::invalid_argument("oracle contradicts an example");
        out.counterexamples.push_back(e);
        return false;
    });
    out.search.work = report.work;
    out.search.status = limited ? SearchStatus::Limit : report.status;
    if (out.search.status != SearchStatus::Found) out.search.term.reset();
    if (out.search.status == SearchStatus::Exhausted &&
        std::any_of(undecided.begin(), undecided.end(), [&](const Term& t) {
            return agrees_all(t, out.counterexamples);
        }))
        out.search.status = SearchStatus::Unknown;
    return out;
}

inline auto finite_reference_oracle(Signature signature, Term reference, FiniteDomain domain,
                                    std::size_t max_rows = 100000) {
    validate_domain(signature, domain);
    if (!reference || !well_typed(reference, signature))
        throw std::invalid_argument("invalid finite oracle reference term");
    return [signature = std::move(signature), reference = std::move(reference),
            domain = std::move(domain), max_rows](const Term& t) -> OracleAnswer {
        if (!t || t->sort() != reference->sort() || !well_typed(t, signature))
            throw std::invalid_argument("invalid finite oracle candidate");
        OracleAnswer answer{Verification::Valid, {}};
        const auto walk = detail::visit_domain(domain, max_rows, [&](const Inputs& in) {
            auto expected = evaluate(reference, in);
            if (!expected) {
                answer.status = Verification::Unknown;
                return true;
            }
            if (evaluate(t, in) == expected) return true;
            answer = {Verification::Counterexample, Example{in, *expected}};
            return false;
        });
        if (walk == detail::DomainWalk::Limit) answer.status = Verification::Unknown;
        return answer;
    };
}
} // namespace libstone::firestone::synth
#endif
