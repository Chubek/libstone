#include <cephyr/hir/Schedule.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

namespace cephyr::hir {
namespace {

constexpr unsigned no_value = std::numeric_limits<unsigned>::max();

} // namespace

unsigned op_latency(Op op, const ScheduleConfig &config)
{
    switch (op) {
    case Op::Mul:
        return config.mul_latency;
    case Op::DivS:
    case Op::DivU:
    case Op::RemS:
    case Op::RemU:
        return config.div_latency;
    case Op::Load:
        return config.load_latency;
    case Op::Store:
        return config.store_latency;
    case Op::Call:
        return config.call_latency;
    case Op::PtrAdd:
        return config.alu_latency;
    case Op::Const:
    case Op::Copy:
    case Op::Add:
    case Op::Sub:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::LShr:
    case Op::AShr:
    case Op::Eq:
    case Op::Ne:
    case Op::SLt:
    case Op::SLtEq:
    case Op::ULt:
    case Op::ULtEq:
    case Op::Select:
    case Op::ZExt:
    case Op::SExt:
    case Op::Trunc:
        return config.alu_latency;
    case Op::Invalid:
        return 1;
    }
    return 1;
}

namespace {

unsigned resource_index(Op op)
{
    switch (op) {
    case Op::Mul:
        return 1;
    case Op::DivS:
    case Op::DivU:
    case Op::RemS:
    case Op::RemU:
        return 2;
    case Op::Load:
        return 3;
    case Op::Store:
        return 4;
    case Op::Call:
        return 6;
    default:
        return 0;
    }
}

} // namespace



bool schedule_function(Function &function, const Facts &facts, const ScheduleConfig &config,
                       ScheduleResult &result, cephyr::Diagnostics &diagnostics,
                       const std::string &file)
{
    (void)facts;
    result = ScheduleResult{};
    result.order.assign(function.blocks.size(), {});
    result.ok = true;
    const bool reorder = config.enabled;

    for (unsigned b = 0; b < function.blocks.size(); ++b) {
        Block &block = function.blocks[b];
        const unsigned count = static_cast<unsigned>(block.insts.size());
        if (count == 0) {
            result.order[b].clear();
            continue;
        }

        std::vector<std::vector<unsigned>> predecessors(count);
        std::vector<std::vector<unsigned>> successors(count);
        std::vector<unsigned> indegree(count, 0);
        std::unordered_map<unsigned, unsigned> definition;
        for (unsigned i = 0; i < count; ++i) {
            if (block.insts[i].has_result)
                definition[block.insts[i].result] = i;
        }

        const auto add_edge = [&](unsigned from, unsigned to) {
            if (from == to)
                return;
            if (std::find(successors[from].begin(), successors[from].end(), to) !=
                successors[from].end())
                return;
            successors[from].push_back(to);
            predecessors[to].push_back(from);
            ++indegree[to];
        };

        for (unsigned i = 0; i < count; ++i) {
            for (const unsigned arg : block.insts[i].args) {
                const auto it = definition.find(arg);
                if (it != definition.end())
                    add_edge(it->second, i);
            }
        }

        // Ordered operations form a chain. This keeps loads, stores and calls in
        // their original relative order even when they have no explicit data
        // dependency.
        unsigned previous_effect = no_value;
        for (unsigned i = 0; i < count; ++i) {
            if (!op_is_memory(block.insts[i].op))
                continue;
            if (previous_effect != no_value)
                add_edge(previous_effect, i);
            previous_effect = i;
        }

        // Critical path priority, measured in latency units.
        std::vector<unsigned> priority(count, 0);
        std::vector<bool> visiting(count, false);
        const auto compute_priority = [&](auto &&self, unsigned node) -> unsigned {
            if (priority[node] != 0)
                return priority[node];
            if (visiting[node])
                return 0; // A malformed cycle; verification reports it later.
            visiting[node] = true;
            unsigned best = 0;
            for (const unsigned successor : successors[node])
                best = std::max(best, self(self, successor));
            visiting[node] = false;
            priority[node] = op_latency(block.insts[node].op, config) + best;
            return priority[node];
        };
        for (unsigned i = 0; i < count; ++i)
            compute_priority(compute_priority, i);

        std::vector<unsigned> ready;
        for (unsigned i = 0; i < count; ++i) {
            if (indegree[i] == 0)
                ready.push_back(i);
        }
        std::vector<unsigned> order;
        order.reserve(count);
        if (!reorder) {
            order.resize(count);
            std::iota(order.begin(), order.end(), 0u);
        }
        unsigned position = 0;
        while (reorder && !ready.empty()) {
            const unsigned horizon = position + std::max(1u, config.window);
            unsigned best_index = no_value;
            for (unsigned i = 0; i < ready.size(); ++i) {
                const unsigned candidate = ready[i];
                if (candidate > horizon && best_index != no_value)
                    continue;
                if (best_index == no_value) {
                    best_index = i;
                    continue;
                }
                const unsigned best = ready[best_index];
                if (priority[candidate] > priority[best] ||
                    (priority[candidate] == priority[best] && candidate < best))
                    best_index = i;
            }
            if (best_index == no_value) {
                result.ok = false;
                diagnostics.error(
                    "hir.schedule.stalled",
                    "scheduler could not find a ready instruction in block '" + block.name + "'",
                    Location{file, block.line, 0});
                return false;
            }
            const unsigned chosen = ready[best_index];
            ready.erase(ready.begin() + best_index);
            order.push_back(chosen);
            ++position;
            for (const unsigned successor : successors[chosen]) {
                if (--indegree[successor] == 0)
                    ready.push_back(successor);
            }
        }

        if (order.size() != count) {
            result.ok = false;
            diagnostics.error(
                "hir.schedule.cycle",
                "dependency cycle in block '" + block.name + "' prevents scheduling",
                Location{file, block.line, 0});
            return false;
        }

        // Resource-constrained earliest-start model. Each functional unit has
        // a configurable number of ports; an operation waits for both its data
        // dependencies and a free port. This makes the schedule observable in
        // the reported cycle estimate even when the dependency critical path is
        // unchanged.
        std::vector<unsigned> start(count, 0);
        std::vector<std::vector<unsigned>> ports(7);
        ports[0].assign(std::max(1u, config.alu_ports), 0);
        ports[1].assign(std::max(1u, config.mul_ports), 0);
        ports[2].assign(std::max(1u, config.div_ports), 0);
        ports[3].assign(std::max(1u, config.load_ports), 0);
        ports[4].assign(std::max(1u, config.store_ports), 0);
        ports[5].assign(std::max(1u, config.branch_ports), 0);
        ports[6].assign(std::max(1u, config.call_ports), 0);
        for (const unsigned node : order) {
            unsigned ready = 0;
            for (const unsigned predecessor : predecessors[node])
                ready = std::max(ready, start[predecessor] +
                                            op_latency(block.insts[predecessor].op, config));
            const unsigned resource = resource_index(block.insts[node].op);
            auto &unit = ports[resource];
            unsigned port = 0;
            for (unsigned i = 1; i < unit.size(); ++i) {
                if (unit[i] < unit[port])
                    port = i;
            }
            start[node] = std::max(ready, unit[port]);
            unit[port] = start[node] + op_latency(block.insts[node].op, config);
        }
        for (unsigned i = 0; i < count; ++i)
            result.estimated_cycles =
                std::max(result.estimated_cycles, start[i] + op_latency(block.insts[i].op, config));
        for (unsigned i = 0; i < count; ++i)
            result.critical_path = std::max(result.critical_path, priority[i]);
        result.scheduled_instructions += count;
        result.order[b] = order;

        // Reorder the block when scheduling is enabled. The move keeps result
        // IDs and instruction bodies.
        if (reorder) {
            std::vector<Inst> reordered;
            reordered.reserve(count);
            for (const unsigned index : order)
                reordered.push_back(std::move(block.insts[index]));
            block.insts = std::move(reordered);
        }
    }
    return true;
}

} // namespace cephyr::hir
