#include "optimal_breaks.hpp"

#include <cassert>
#include <cmath>
#include <functional>
#include <limits>
#include <vector>

using namespace quoinstone::layout;

int main() {
    // A longer shaped line can fit even when its prefix does not.
    auto nonmonotone = [](std::size_t from, std::size_t to) {
        if (from == 0 && to == 1) return MeasuredLine{11, 0};
        if (from == 0 && to == 2) return MeasuredLine{9, 2};
        return MeasuredLine{1, 1};
    };
    auto r = optimal_breaks({false, false, false}, 10, 10, nonmonotone);
    assert(r.status == BreakStatus::success);
    assert((r.positions == std::vector<std::size_t>{0, 2}));

    // Compare paths, rather than greedily taking the furthest fitting line.
    auto costs = [](std::size_t a, std::size_t b) {
        if (a == 0 && b == 3) return MeasuredLine{20, 0};
        if (a == 0 && b == 2) return MeasuredLine{5, 50};
        return MeasuredLine{5, 1};
    };
    r = optimal_breaks({false, false, false, false}, 10, 10, costs);
    assert(r.status == BreakStatus::success && r.cost == 2);
    assert((r.positions == std::vector<std::size_t>{0, 1, 3}));

    // Mandatory boundaries cannot be crossed, even by a cheaper line.
    r = optimal_breaks({false, true, false}, 10, 10, nonmonotone);
    assert(r.status == BreakStatus::no_layout);
    r = optimal_breaks({false, true, false}, 10, 10,
                       [](std::size_t, std::size_t) { return MeasuredLine{1, 1}; });
    assert((r.positions == std::vector<std::size_t>{0, 1, 2}));
    assert(r.status == BreakStatus::success && r.cost == 2);

    r = optimal_breaks({false, false}, 10, 0, nonmonotone);
    assert(r.status == BreakStatus::work_limit && r.measurements == 0);
    r = optimal_breaks({true, false}, 10, 1, nonmonotone);
    assert(r.status == BreakStatus::invalid_input);
    r = optimal_breaks({false, false}, std::numeric_limits<double>::quiet_NaN(), 1, nonmonotone);
    assert(r.status == BreakStatus::invalid_input);
    r = optimal_breaks({false, false}, 10, 1, [](std::size_t, std::size_t) {
        return MeasuredLine{1, std::numeric_limits<double>::infinity()};
    });
    assert(r.status == BreakStatus::invalid_input);
    r = optimal_breaks({false, true, false}, 10, 2, [](std::size_t, std::size_t) {
        return MeasuredLine{1, std::numeric_limits<double>::max()};
    });
    assert(r.status == BreakStatus::invalid_input);

    // Exhaustively enumerate paths in small graphs and compare their optima.
    unsigned seed = 42;
    for (unsigned trial = 0; trial < 500; ++trial) {
        constexpr std::size_t n = 7;
        MeasuredLine graph[n][n]{};
        std::vector<bool> forced(n, false);
        for (std::size_t i = 1; i + 1 < n; ++i) {
            seed = seed * 1664525u + 1013904223u;
            forced[i] = (seed >> 28) == 0;
        }
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 1; j < n; ++j) {
                seed = seed * 1664525u + 1013904223u;
                graph[i][j] = {double((seed >> 16) % 15), double((seed >> 24) % 20)};
            }
        double best = std::numeric_limits<double>::infinity();
        std::function<void(std::size_t, double)> visit = [&](std::size_t at, double sum) {
            if (at == n - 1) { best = std::min(best, sum); return; }
            for (std::size_t next = at + 1; next < n; ++next) {
                if (graph[at][next].width <= 10)
                    visit(next, sum + graph[at][next].cost);
                if (forced[next]) break;
            }
        };
        visit(0, 0);
        r = optimal_breaks(forced, 10, 100, [&](std::size_t a, std::size_t b) {
            return graph[a][b];
        });
        if (std::isfinite(best)) {
            assert(r.status == BreakStatus::success && r.cost == best);
            assert(r.positions.front() == 0 && r.positions.back() == n - 1);
        } else {
            assert(r.status == BreakStatus::no_layout);
        }
    }
}
