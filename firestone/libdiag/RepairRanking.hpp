#pragma once
#include "RepairCandidate.hpp"

namespace firestone::diag {
inline std::size_t changed_bytes(const FixIt& proposal) {
    std::size_t bytes = 0;
    for (const auto& edit : proposal.edits)
        for (auto count : {edit.expected.size(), edit.replacement.size()}) {
            if (count > std::numeric_limits<std::size_t>::max() - bytes)
                return std::numeric_limits<std::size_t>::max();
            bytes += count;
        }
    return bytes;
}
// Evidence comes first, then provider cost, number of edits, total replaced
// plus inserted bytes. Stable ordering preserves provider order on exact ties.
inline void rank_repairs(std::vector<RepairEvaluation>& candidates) {
    auto key = [](const RepairEvaluation& e) {
        return std::make_tuple(e.state, e.candidate.cost, e.candidate.proposal.edits.size(),
                               changed_bytes(e.candidate.proposal));
    };
    std::stable_sort(candidates.begin(), candidates.end(),
                     [&](const auto& a, const auto& b) { return key(a) < key(b); });
}
} // namespace firestone::diag
