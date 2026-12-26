#pragma once
#include "../libdiag/RepairEngine.hpp"
#include <limits>

namespace firestone::repair {
enum class SearchStatus { Exhausted, Found, Limit, Unknown, AlreadyValid };
struct SearchLimits {
    std::size_t maximum_results = 64;
    std::size_t maximum_states = 4096;
    std::size_t maximum_work = 100000;
    std::size_t maximum_depth = 3;
    std::size_t maximum_cost = std::numeric_limits<std::size_t>::max();
};
template<class T>
struct SearchReport {
    SearchStatus status = SearchStatus::Exhausted;
    std::vector<T> results;
    std::size_t states = 0, work = 0;
};
inline std::size_t saturated_add(std::size_t a, std::size_t b) {
    return b > std::numeric_limits<std::size_t>::max() - a ?
           std::numeric_limits<std::size_t>::max() : a + b;
}
inline bool consume(std::size_t& count, std::size_t maximum, std::size_t amount = 1) {
    if (count > maximum || amount > maximum - count) return false;
    count += amount; return true;
}
inline diag::RepairCandidate make_candidate(const diag::SourceManager& sources, diag::SourceSpan span,
                                            std::string replacement, std::string id, std::string explanation,
                                            std::size_t cost, diag::Applicability applicability = diag::Applicability::MaybeIncorrect) {
    return {std::move(id), diag::fix(std::move(explanation),
            {diag::make_edit(sources, std::move(span), std::move(replacement))}, applicability), cost};
}
inline SearchLimits provider_limits(SearchLimits limits, std::size_t remaining) {
    limits.maximum_results = std::min(limits.maximum_results, remaining);
    return limits;
}
namespace detail {
inline bool concrete_fix(const diag::FixIt& fix) {
    return !fix.explanation.empty() && !fix.edits.empty() &&
           diag::valid_applicability(fix.applicability) &&
           fix.applicability != diag::Applicability::HasPlaceholders;
}
} // namespace detail
} // namespace firestone::repair
