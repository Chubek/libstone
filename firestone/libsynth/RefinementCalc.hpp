#ifndef FIRESTONE_LIBSYNTH_REFINEMENT_CALC_HPP
#define FIRESTONE_LIBSYNTH_REFINEMENT_CALC_HPP
#include "TypeDirectedSynthesis.hpp"

namespace libstone::firestone::synth {

struct Contract {
    Signature inputs;
    Sort output;
    Term requires_term; // Boolean over inputs only; null means true.
    Term ensures_term;  // Boolean with result appended to inputs; null means true.
};
using FiniteDomain = std::vector<std::vector<Value>>;
enum class Violation { None, UndefinedPrecondition, UndefinedResult, UndefinedPostcondition, FalsePostcondition };
enum class Verification { Valid, Counterexample, Unknown };
struct VerificationResult {
    Verification status;
    Violation reason = Violation::None;
    std::size_t checked = 0; // Cartesian tuples visited, including precondition-false rows.
    std::size_t applicable = 0;
    std::optional<Inputs> witness;
};

inline Signature validate_contract(const Contract& c) {
    if (c.inputs.size() > 128 || !valid_sort(c.output) ||
        !std::all_of(c.inputs.begin(), c.inputs.end(), valid_sort))
        throw std::invalid_argument("invalid contract signature");
    auto post = c.inputs;
    post.push_back(c.output);
    if ((c.requires_term && (c.requires_term->sort() != Sort::Bool ||
                             !well_typed(c.requires_term, c.inputs))) ||
        (c.ensures_term && (c.ensures_term->sort() != Sort::Bool ||
                            !well_typed(c.ensures_term, post))))
        throw std::invalid_argument("invalid refinement predicate");
    return post;
}

inline void validate_domain(std::span<const Sort> sig, const FiniteDomain& domain) {
    if (domain.size() != sig.size()) throw std::invalid_argument("domain arity mismatch");
    for (std::size_t i = 0; i < sig.size(); ++i) {
        if (!valid_sort(sig[i])) throw std::invalid_argument("invalid domain sort");
        for (auto v : domain[i])
            if (sort_of(v) != sig[i]) throw std::invalid_argument("invalid domain element");
    }
}

namespace detail {
enum class DomainWalk { Complete, Stopped, Limit };

template<class Visitor>
DomainWalk visit_domain(const FiniteDomain& domain, std::size_t max_rows, Visitor&& visit) {
    Inputs tuple;
    tuple.reserve(domain.size());
    for (const auto& coordinate : domain) {
        if (coordinate.empty()) return DomainWalk::Complete;
        tuple.push_back(coordinate.front());
    }
    std::vector<std::size_t> indices(domain.size());
    for (std::size_t count = 0; count < max_rows; ++count) {
        if (!visit(tuple)) return DomainWalk::Stopped;
        auto next = domain.size();
        while (next && ++indices[next - 1] == domain[next - 1].size()) {
            --next;
            indices[next] = 0;
            tuple[next] = domain[next].front();
        }
        if (!next) return DomainWalk::Complete;
        tuple[next - 1] = domain[next - 1][indices[next - 1]];
    }
    return DomainWalk::Limit;
}

inline VerificationResult check_refinement(const Contract& c, const Term& t,
                                           const FiniteDomain& domain, std::size_t max_rows) {
    VerificationResult r{Verification::Valid, Violation::None, 0, 0, std::nullopt};
    Inputs post_inputs;
    auto unknown = [&](Violation reason, const Inputs& in) {
        if (r.status == Verification::Valid) {
            r.status = Verification::Unknown;
            r.reason = reason;
            r.witness = in;
        }
        return true;
    };
    const auto walk = visit_domain(domain, max_rows, [&](const Inputs& in) {
        ++r.checked;
        const auto pre = c.requires_term ? evaluate(c.requires_term, in) : Value{true};
        if (!pre) return unknown(Violation::UndefinedPrecondition, in);
        if (!std::get<bool>(*pre)) return true;
        ++r.applicable;
        auto fail = [&](Violation reason) {
            r.status = Verification::Counterexample;
            r.reason = reason;
            r.witness = in;
            return false;
        };
        auto value = evaluate(t, in);
        if (!value) return fail(Violation::UndefinedResult);
        if (!c.ensures_term) return true;
        post_inputs.assign(in.begin(), in.end());
        post_inputs.push_back(*value);
        auto post = evaluate(c.ensures_term, post_inputs);
        if (!post) return unknown(Violation::UndefinedPostcondition, in);
        return std::get<bool>(*post) || fail(Violation::FalsePostcondition);
    });
    if (walk == DomainWalk::Limit) r.status = Verification::Unknown;
    return r;
}

inline void validate_refinement_grammar(const Grammar& grammar, HoleId root, const Contract& contract) {
    (void)validate_contract(contract);
    if (grammar.signature() != contract.inputs || grammar.hole(root).sort != contract.output)
        throw std::invalid_argument("contract does not match grammar signature");
}

template<class Verify>
SearchResult search_refinement(const Grammar& grammar, HoleId root, SearchBudget budget,
                               Strategy strategy, Verify&& verify) {
    Term solution;
    bool unknown = false;
    const auto report = enumerate_candidates(grammar, root, budget, strategy, [&](const Term& term) {
        const auto status = verify(term);
        unknown |= status == Verification::Unknown;
        if (status != Verification::Valid) return false;
        solution = term;
        return true;
    });
    const auto status = report.status == SearchStatus::Exhausted && unknown
                      ? SearchStatus::Unknown : report.status;
    return {status, status == SearchStatus::Found ? std::move(solution) : Term{}, report.work};
}
} // namespace detail

// Empty coordinate => zero tuples; zero coordinates => one empty tuple.
// Prefer a definite counterexample to an earlier undefined predicate.
inline VerificationResult verify_refinement(const Contract& c, const Term& t,
                                             const FiniteDomain& domain,
                                             std::size_t max_rows = 100000) {
    (void)validate_contract(c);
    validate_domain(c.inputs, domain);
    if (!t || t->sort() != c.output || !well_typed(t, c.inputs))
        throw std::invalid_argument("invalid contract candidate");
    return detail::check_refinement(c, t, domain, max_rows);
}

// Search for a term that satisfies the pre/postcondition on the finite domain.
// max_rows is per candidate; an undecided candidate cannot establish success.
inline SearchResult synthesize_refinement(const Grammar& g, HoleId root, const Contract& contract,
                                          const FiniteDomain& domain, SearchBudget budget = {},
                                          Strategy strategy = Strategy::BottomUp,
                                          std::size_t max_rows = 100000) {
    detail::validate_refinement_grammar(g, root, contract);
    validate_domain(contract.inputs, domain);
    return detail::search_refinement(g, root, budget, strategy, [&](const Term& term) {
        return detail::check_refinement(contract, term, domain, max_rows).status;
    });
}

} // namespace libstone::firestone::synth
#endif
