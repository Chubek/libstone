#include "sequentir/scheduling.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <set>

namespace sequentir {
Schedule schedule_low_pressure(const Program& p, const Target& target) {
    verify(p);
    Schedule result;
    for (const auto& function : p.functions) for (const auto& join : function.joins) {
        const auto n = join.cuts.size();
        std::vector<std::set<std::size_t>> deps(n);
        std::map<std::string, std::size_t> definitions, remaining;
        std::optional<std::size_t> barrier;
        auto count = [&](const Operand& operand) {
            if (!operand.literal()) ++remaining[operand.text];
        };
        for (std::size_t i = 0; i < n; ++i) {
            const auto& cut = join.cuts[i];
            for (const auto& arg : cut.args) {
                count(arg);
                if (!arg.literal()) {
                    const auto def = definitions.find(arg.text);
                    if (def != definitions.end()) deps[i].insert(def->second);
                }
            }
            if (effectful(cut)) {
                if (barrier) deps[i].insert(*barrier);
                barrier = i;
            }
            definitions[cut.into.name] = i;
        }
        const auto& exit = join.exit;
        if (exit.kind != Transfer::Kind::jump) count(exit.value);
        if (exit.kind != Transfer::Kind::ret)
            for (const auto& arg : exit.yes.args) count(arg);
        if (exit.kind == Transfer::Kind::branch)
            for (const auto& arg : exit.no.args) count(arg);

        std::vector<std::uint64_t> critical(n, 0);
        for (std::size_t i = n; i > 0; --i) {
            const auto k = i - 1;
            const auto latency = std::max(1u, target.latency(join.cuts[k]));
            const auto max = std::numeric_limits<std::uint64_t>::max();
            critical[k] = critical[k] > max - latency ? max : critical[k] + latency;
            for (auto pred : deps[k]) critical[pred] = std::max(critical[pred], critical[k]);
        }
        auto& order = result[function.name][join.name].order;
        std::set<std::size_t> done;
        while (order.size() != n) {
            std::optional<std::size_t> best;
            std::size_t best_gain = 0;
            for (std::size_t i = 0; i < n; ++i) {
                if (done.count(i) || !std::includes(done.begin(), done.end(),
                                                   deps[i].begin(), deps[i].end())) continue;
                std::map<std::string, std::size_t> used;
                for (const auto& arg : join.cuts[i].args)
                    if (!arg.literal()) ++used[arg.text];
                // Adding one for an unused result makes gain nonnegative and
                // is equivalent to subtracting one for a newly live result.
                std::size_t gain = remaining[join.cuts[i].into.name] == 0 ? 1 : 0;
                for (const auto& use : used)
                    if (remaining.at(use.first) == use.second) ++gain;
                if (!best || gain > best_gain ||
                    (gain == best_gain && critical[i] > critical[*best])) {
                    best = i;
                    best_gain = gain;
                }
            }
            if (!best) throw Error("cyclic cut dependencies");
            for (const auto& arg : join.cuts[*best].args)
                if (!arg.literal()) --remaining.at(arg.text);
            order.push_back(*best);
            done.insert(*best);
        }
    }
    verify_schedule(p, result);
    return result;
}
}
