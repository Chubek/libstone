#pragma once
#include "Common.hpp"

namespace firestone::repair {
struct DistanceResult { std::optional<std::size_t> distance; std::size_t work = 0; };

// Unit-cost optimal string alignment (restricted adjacent transpositions).
// Operates on bytes; a Unicode-aware frontend can supply its own metric.
// The budget counts DP cells and prevents allocation of an unbounded row.
inline DistanceResult edit_distance(std::string_view a, std::string_view b, std::size_t maximum_work = 100000,
                                    bool allow_transposition = true) {
    if (a.size() < b.size()) std::swap(a, b);
    DistanceResult out;
    if (b.empty()) { out.distance = a.size(); return out; }
    if (b.size() == std::numeric_limits<std::size_t>::max() ||
        a.size() > maximum_work / b.size()) return out;
    std::vector<std::size_t> previous(b.size() + 1), current(b.size() + 1), older(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) previous[j] = j;
    for (std::size_t i = 1; i <= a.size(); ++i) {
        current[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j) {
            auto value = std::min({previous[j] + 1, current[j - 1] + 1, previous[j - 1] + (a[i - 1] != b[j - 1])});
            if (allow_transposition && i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                value = std::min(value, older[j - 2] + 1);
            current[j] = value;
            ++out.work;
        }
        older.swap(previous); previous.swap(current);
    }
    out.distance = previous.back();
    return out;
}
} // namespace firestone::repair
