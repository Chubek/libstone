#include "LibSynth.hpp"
#include <chrono>
#include <iostream>
using namespace libstone::firestone::synth;

int main() {
    const auto problem = parse_natural_problem(
        "Given Int x, Bool y.\nReturn Int.\nUse constants -1, 0, true.\n"
        "Allow add, less, if, not.\nFor 2, true, expect 2.");
    std::size_t counts[2]{};
    for (auto strategy : {Strategy::BottomUp, Strategy::TypeDirected}) {
        const auto typed = strategy == Strategy::TypeDirected;
        auto& candidates = counts[typed];
        const auto start = std::chrono::steady_clock::now();
        auto report = enumerate_candidates(problem.grammar,problem.root,{7,200000,10000},strategy,
                                            [&](const Term&) { ++candidates; return false; });
        const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start);
        if (report.status != SearchStatus::Exhausted) return 1;
        std::cout << (typed ? "type-directed" : "bottom-up")
                  << " candidates=" << candidates << " retained=" << report.retained
                  << " work=" << report.work << " microseconds=" << elapsed.count() << '\n';
    }
    return counts[0] == counts[1] && counts[0] != 0 ? 0 : 2;
}
