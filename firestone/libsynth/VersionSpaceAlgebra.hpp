#ifndef FIRESTONE_LIBSYNTH_VERSION_SPACE_ALGEBRA_HPP
#define FIRESTONE_LIBSYNTH_VERSION_SPACE_ALGEBRA_HPP
#include "BottomUpEnumeration.hpp"
#include <map>

namespace libstone::firestone::synth {

// An exact, explicitly materialized finite version space. Equality is
// syntactic; observation filters are applied only to the requested space.
class VersionSpace {
    Signature sig_;
    Sort sort_;
    std::map<std::string, Term> terms_;
    void compatible(const VersionSpace& other) const {
        if (sig_ != other.sig_ || sort_ != other.sort_)
            throw std::invalid_argument("incompatible version spaces");
    }
public:
    VersionSpace(Signature sig, Sort sort) : sig_(std::move(sig)), sort_(sort) {
        if (!valid_sort(sort_) || !std::all_of(sig_.begin(), sig_.end(), valid_sort))
            throw std::invalid_argument("invalid version space signature");
    }
    const Signature& signature() const noexcept { return sig_; }
    Sort sort() const noexcept { return sort_; }
    const std::map<std::string, Term>& terms() const noexcept { return terms_; }
    bool insert(Term t) {
        if (!t || t->sort() != sort_ || !well_typed(t, sig_))
            throw std::invalid_argument("invalid version space member");
        auto key = term_text(t);
        return terms_.emplace(std::move(key), std::move(t)).second;
    }
    VersionSpace unite(const VersionSpace& other) const {
        compatible(other);
        auto result = *this;
        result.terms_.insert(other.terms_.begin(), other.terms_.end());
        return result;
    }
    VersionSpace intersect(const VersionSpace& other) const {
        compatible(other);
        VersionSpace result(sig_, sort_);
        for (const auto& [key, t] : terms_)
            if (other.terms_.contains(key)) result.terms_.emplace(key, t);
        return result;
    }
    VersionSpace subtract(const VersionSpace& other) const {
        compatible(other);
        VersionSpace result(sig_, sort_);
        for (const auto& [key, t] : terms_)
            if (!other.terms_.contains(key)) result.terms_.emplace(key, t);
        return result;
    }
    VersionSpace observe(std::span<const Example> rows) const {
        for (const auto& e : rows)
            if (!conforms(e.inputs, sig_) || sort_of(e.output) != sort_)
                throw std::invalid_argument("invalid version space observation");
        VersionSpace result(sig_, sort_);
        for (const auto& [key, t] : terms_)
            if (std::all_of(rows.begin(), rows.end(), [&](const auto& e){ return agrees(t, e); }))
                result.terms_.emplace(key, t);
        return result;
    }
};

struct VersionSpaceResult {
    VersionSpace space;
    EnumerationReport report; // Limit may leave a partial space.
};

inline VersionSpaceResult enumerate_space(const Grammar& g, HoleId root, SearchBudget budget = {}) {
    VersionSpace out(g.signature(), g.hole(root).sort);
    auto report = enumerate_bottom_up(g, root, budget, [&](const Term& t){ out.insert(t); return false; });
    return {std::move(out), report};
}

// Join constructs every well-typed application of op over the argument spaces
// within max_size. It returns an explicit Limit rather than silently truncating.
inline VersionSpaceResult join_spaces(Op op, std::span<const VersionSpace> args,
                                      SearchBudget budget = {}) {
    detail::validate_budget(budget);
    if (args.empty() || args.size() > Expr::max_arity) throw std::invalid_argument("invalid join arity");
    Signature sorts;
    for (const auto& a : args) {
        if (a.signature() != args.front().signature()) throw std::invalid_argument("join signature mismatch");
        sorts.push_back(a.sort());
    }
    const auto sort = result_sort(op, sorts);
    if (!sort) throw std::invalid_argument("ill-typed version space join");
    VersionSpace out(args.front().signature(), *sort);
    detail::SearchMeter meter{budget, {}};
    std::vector<Term> chosen;
    auto visit = [&](auto&& recurse, std::size_t n) -> bool {
        if (!meter.tick()) return false;
        if (chosen.size() == args.size()) {
            if (!meter.retain()) return false;
            out.insert(Expr::apply(op, chosen));
            return true;
        }
        for (const auto& [key, t] : args[chosen.size()].terms()) {
            (void)key;
            if (!meter.tick()) return false;
            if (t->size() > budget.max_size - n || t->depth() == Expr::max_depth) continue;
            chosen.push_back(t);
            const auto ok = recurse(recurse, n + t->size());
            chosen.pop_back();
            if (!ok) return false;
        }
        return true;
    };
    if (budget.max_size) visit(visit, 1);
    return {std::move(out), meter.report};
}

} // namespace libstone::firestone::synth
#endif
