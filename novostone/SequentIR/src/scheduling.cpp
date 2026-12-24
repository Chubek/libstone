#include "sequentir/scheduling.hpp"
#include "firestone/libisched/ListSched.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace sequentir {
namespace {
using Dependency = firestone::isched::DependencyKind;
using Dependencies = std::vector<std::map<std::size_t, Dependency>>;

Dependencies dependencies(const Join& join) {
    Dependencies result(join.cuts.size());
    std::map<std::string, std::size_t> definitions;
    std::optional<std::size_t> last_effect;
    for (std::size_t i = 0; i < join.cuts.size(); ++i) {
        const auto& cut = join.cuts[i];
        for (const auto& arg : cut.args) {
            const auto def = definitions.find(arg.text);
            if (def != definitions.end()) result[i].emplace(def->second, Dependency::Data);
        }
        if (effectful(cut)) {
            if (last_effect) result[i].emplace(*last_effect, Dependency::Control);
            last_effect = i;
        }
        definitions.emplace(cut.into.name, i);
    }
    return result;
}

bool ready(const std::map<std::size_t, Dependency>& incoming, const std::vector<bool>& done) {
    return std::all_of(incoming.begin(), incoming.end(), [&](const auto& edge) {
        return done[edge.first];
    });
}

std::vector<std::uint64_t> critical_paths(const Join& join, const Dependencies& deps,
                                          const Target& target) {
    std::vector<std::uint64_t> critical(deps.size());
    for (std::size_t i = deps.size(); i > 0; --i) {
        const auto k = i - 1;
        const auto latency = std::max(1u, target.latency(join.cuts[k]));
        const auto max = std::numeric_limits<std::uint64_t>::max();
        critical[k] = critical[k] > max - latency ? max : critical[k] + latency;
        for (const auto& edge : deps[k])
            critical[edge.first] = std::max(critical[edge.first], critical[k]);
    }
    return critical;
}
} // namespace

Schedule schedule(const Program& p, const Target& target) {
    verify(p);
    Schedule result;
    for (const auto& function : p.functions) for (const auto& join : function.joins) {
        const auto deps = dependencies(join);
        const auto critical = critical_paths(join, deps, target);
        auto& order = result[function.name][join.name].order;
        std::vector<bool> done(deps.size());
        while (order.size() != deps.size()) {
            std::optional<std::size_t> best;
            for (std::size_t i = 0; i < deps.size(); ++i)
                if (!done[i] && ready(deps[i], done) && (!best || critical[i] > critical[*best]))
                    best = i;
            if (!best) throw Error("cyclic cut dependencies");
            order.push_back(*best);
            done[*best] = true;
        }
    }
    return result;
}

void verify_schedule(const Program& p, const Schedule& schedule) {
    verify(p);
    for (const auto& function : p.functions) {
        const auto f = schedule.find(function.name);
        if (f == schedule.end()) throw Error("missing schedule for function " + function.name);
        for (const auto& join : function.joins) {
            const auto j = f->second.find(join.name);
            if (j == f->second.end())
                throw Error("missing schedule for join " + function.name + "/" + join.name);
            const auto& order = j->second.order;
            const auto deps = dependencies(join);
            if (order.size() != deps.size()) throw Error("invalid schedule size");
            std::vector<bool> done(deps.size());
            for (auto index : order) {
                if (index >= deps.size() || done[index] || !ready(deps[index], done))
                    throw Error("invalid schedule dependency");
                done[index] = true;
            }
        }
    }
}

Schedule schedule_low_pressure(const Program& p, const Target& target) {
    verify(p);
    Schedule result;
    for (const auto& function : p.functions) for (const auto& join : function.joins) {
        const auto n = join.cuts.size();
        const auto deps = dependencies(join);
        std::map<std::string, std::size_t> remaining;
        auto count = [&](const Operand& operand) {
            if (!operand.literal()) ++remaining[operand.text];
        };
        for (const auto& cut : join.cuts)
            for (const auto& arg : cut.args) count(arg);
        const auto& exit = join.exit;
        if (exit.kind != Transfer::Kind::jump) count(exit.value);
        if (exit.kind != Transfer::Kind::ret)
            for (const auto& arg : exit.yes.args) count(arg);
        if (exit.kind == Transfer::Kind::branch)
            for (const auto& arg : exit.no.args) count(arg);

        const auto critical = critical_paths(join, deps, target);
        auto& order = result[function.name][join.name].order;
        std::vector<bool> done(n);
        while (order.size() != n) {
            std::optional<std::size_t> best;
            std::size_t best_gain = 0;
            for (std::size_t i = 0; i < n; ++i) {
                if (done[i] || !ready(deps[i], done)) continue;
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
            done[*best] = true;
        }
    }
    verify_schedule(p, result);
    return result;
}

Schedule schedule_firestone(const Program& p, const Target& target,
                            const FirestoneScheduleOptions& options) {
    namespace isched = firestone::isched;
    verify(p);
    const isched::Machine machine{options.issue_width, options.resources};
    Schedule result;
    for (const auto& function : p.functions) for (const auto& join : function.joins) {
        try {
            isched::Graph graph;
            for (const auto& cut : join.cuts) {
                const auto resource = options.resource ? options.resource(cut) : ScheduleResource{};
                isched::Operation operation;
                operation.opcode = cut.op;
                operation.latency = std::max(1u, target.latency(cut));
                operation.resource = resource.name;
                operation.occupancy = resource.occupancy;
                operation.units = resource.units;
                graph.add(std::move(operation));
            }
            const auto deps = dependencies(join);
            for (std::size_t i = 0; i < deps.size(); ++i)
                for (const auto& [pred, kind] : deps[i])
                    graph.depend(pred, i, graph.node(pred).latency, kind);
            const auto scheduled = isched::ListSched{}.schedule(graph, machine);
            const auto diagnostics = isched::verify(graph, machine, scheduled);
            if (!diagnostics.empty()) throw Error(diagnostics.front().message);
            result[function.name][join.name].order = scheduled.order();
        } catch (const std::invalid_argument& error) {
            throw Error("Firestone schedule " + function.name + "/" + join.name + ": " + error.what());
        } catch (const std::overflow_error& error) {
            throw Error("Firestone schedule " + function.name + "/" + join.name + ": " + error.what());
        }
    }
    verify_schedule(p, result);
    return result;
}
}
