#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace quoinstone::layout {

// The caller owns an ordered list of break positions. Entry 0 is the start;
// mandatory[i] means no line may cross position i. The final position is
// always a terminal boundary, regardless of its mandatory flag.
struct MeasuredLine {
    double width;
    double cost; // finite, nonnegative demerit, including any hyphen penalty
};

enum class BreakStatus { success, no_layout, invalid_input, work_limit };

struct BreakResult {
    BreakStatus status;
    // Break-position indices, including 0 and the final position.
    std::vector<std::size_t> positions;
    double cost;
    std::size_t measurements;
};

// Find a minimum-cost path through all feasible measured lines. The callback
// receives indices (from, to), and must measure the exact line as rendered,
// including any inserted hyphen and excluding any discarded trailing glue.
// No monotonicity of width is assumed: shaping a longer range can make it
// narrower. Equal-cost ties keep the first discovered path.
//
// max_measurements bounds callback invocations, including over-width lines.
// A callback exception propagates. This function does not implement Unicode
// segmentation, shaping, justification, or TeX's fitness-class demerits.
template<class Measure>
BreakResult optimal_breaks(const std::vector<bool>& mandatory, double max_width,
                           std::size_t max_measurements, Measure measure) {
    const auto n = mandatory.size();
    if (n < 2 || !std::isfinite(max_width) || max_width < 0 || mandatory[0])
        return {BreakStatus::invalid_input, {}, 0, 0};
    std::vector<double> costs(n, 0);
    std::vector<std::size_t> previous(n, n);
    std::vector<bool> reached(n, false);
    reached[0] = true;
    std::size_t work = 0;
    for (std::size_t from = 0; from + 1 < n; ++from) {
        if (!reached[from]) continue;
        for (std::size_t to = from + 1; to < n; ++to) {
            if (work == max_measurements)
                return {BreakStatus::work_limit, {}, 0, work};
            ++work;
            const auto line = measure(from, to);
            if (!std::isfinite(line.width) || line.width < 0 ||
                !std::isfinite(line.cost) || line.cost < 0)
                return {BreakStatus::invalid_input, {}, 0, work};
            if (line.width <= max_width) {
                const double cost = costs[from] + line.cost;
                if (!std::isfinite(cost))
                    return {BreakStatus::invalid_input, {}, 0, work};
                if (!reached[to] || cost < costs[to]) {
                    reached[to] = true;
                    costs[to] = cost;
                    previous[to] = from;
                }
            }
            if (mandatory[to]) break;
        }
    }
    if (!reached.back()) return {BreakStatus::no_layout, {}, 0, work};
    std::vector<std::size_t> result;
    for (std::size_t at = n - 1; at != 0; at = previous[at])
        result.push_back(at);
    result.push_back(0);
    std::reverse(result.begin(), result.end());
    return {BreakStatus::success, std::move(result), costs.back(), work};
}

} // namespace quoinstone::layout
