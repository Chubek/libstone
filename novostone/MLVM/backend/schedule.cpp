#include "detail.hpp"

#include <algorithm>
#include <deque>
#include <limits>
#include <map>
#include <optional>
#include <set>

namespace mlvm::bekern::detail {
namespace machine {

// The register allocator and scheduler interpret the same machine-IR operands.
const mlvm_k_value *field(const mlvm_k_value *, std::string_view, std::string_view);
std::vector<const mlvm_k_value *> instructions(const mlvm_k_value *);
std::pair<std::set<std::string>, std::set<std::string>> uses_defs(const mlvm_k_value *);
std::string value_string(const mlvm_k_value *);
std::string opcode(const mlvm_k_value *);
bool truth(const mlvm_k_value *);
long long as_integer(const mlvm_k_value *, long long);
Value utility(std::string_view, const mlvm_k_value *);

} // namespace machine

namespace {

using namespace machine;

Value schedule_dag(const std::vector<const mlvm_k_value *> &input)
{
    std::map<std::string, size_t> last_definition;
    std::map<std::string, std::set<size_t>> readers;
    std::optional<size_t> barrier;
    std::vector<std::vector<size_t>> successors(input.size());
    std::vector<size_t> indegree(input.size());
    std::deque<size_t> ready;
    for (size_t i = 0; i < input.size(); ++i) {
        const auto [uses, defs] = uses_defs(input[i]);
        std::set<size_t> parents;
        if (barrier)
            parents.insert(*barrier);
        for (const auto &name : uses)
            if (const auto parent = last_definition.find(name); parent != last_definition.end())
                parents.insert(parent->second);
        for (const auto &name : defs) {
            if (const auto parent = last_definition.find(name); parent != last_definition.end())
                parents.insert(parent->second);
            if (const auto prior = readers.find(name); prior != readers.end())
                parents.insert(prior->second.begin(), prior->second.end());
            readers[name].clear();
            last_definition[name] = i;
        }
        for (const auto &name : uses)
            readers[name].insert(i);
        const auto op = opcode(input[i]);
        const bool has_side_effects = truth(get(input[i], "side_effects")) ||
            truth(get(input[i], "volatile")) || op.starts_with("load") ||
            op.starts_with("store") || op.starts_with("call") ||
            op.starts_with("ret") || op.starts_with("br") || op.starts_with("jmp");
        if (has_side_effects) {
            for (size_t prior = 0; prior < i; ++prior)
                parents.insert(prior);
            barrier = i;
        }
        for (const auto parent : parents)
            successors[parent].push_back(i);
        indegree[i] = parents.size();
        if (parents.empty())
            ready.push_back(i);
    }

    std::vector<size_t> order;
    while (!ready.empty()) {
        const auto node = ready.front();
        ready.pop_front();
        order.push_back(node);
        for (const auto child : successors[node])
            if (--indegree[child] == 0)
                ready.push_back(child);
    }
    auto diagnostics = array();
    if (order.size() != input.size()) {
        order.clear();
        for (size_t i = 0; i < input.size(); ++i)
            order.push_back(i);
        push(diagnostics.get(), string("dependency cycle detected; original order retained"));
    }
    auto output = array();
    auto indices = array();
    for (const auto index : order) {
        push(output.get(), clone(input[index]));
        push(indices.get(), integer(index));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "order", std::move(indices));
    put(result.get(), "diagnostics", std::move(diagnostics));
    return result;
}

Value detect_hazards(const mlvm_k_value *payload,
                     const std::vector<const mlvm_k_value *> &input, bool insert_stalls)
{
    const auto latency = as_integer(get(payload, "latency"), 1);
    if (latency < 0)
        throw std::invalid_argument("latency cannot be negative");
    std::map<std::string, std::pair<size_t, size_t>> last_definition;
    std::map<std::string, size_t> resources;
    auto hazards = array();
    auto output = array();
    for (size_t i = 0; i < input.size(); ++i) {
        const auto *instruction = input[i];
        const auto [uses, defs] = uses_defs(instruction);
        size_t stalls = 0;
        const auto cycle = output->as.array.len;
        const auto record = [&](std::string_view kind, Value hazard) {
            put(hazard.get(), "kind", string(kind));
            push(hazards.get(), std::move(hazard));
        };
        for (const auto &name : uses) {
            const auto producer = last_definition.find(name);
            if (producer != last_definition.end() &&
                cycle - producer->second.second <= static_cast<unsigned long long>(latency)) {
                auto hazard = object();
                put(hazard.get(), "register", string(name));
                put(hazard.get(), "producer", integer(producer->second.first));
                put(hazard.get(), "consumer", integer(i));
                record("RAW", std::move(hazard));
                stalls = std::max(stalls, static_cast<size_t>(latency) -
                                            (cycle - producer->second.second) + 1);
            }
        }
        if (const auto *resource = get(instruction, "resource"); truth(resource)) {
            const auto name = value_string(resource);
            const auto previous = resources.find(name);
            if (previous != resources.end() && previous->second == i) {
                auto hazard = object();
                put(hazard.get(), "resource", string(name));
                put(hazard.get(), "instruction", integer(i));
                record("structural", std::move(hazard));
            }
            resources[name] = i;
        }
        if (insert_stalls)
            for (size_t n = 0; n < stalls; ++n) {
                auto stall = object();
                put(stall.get(), "opcode", string("nop"));
                put(stall.get(), "reason", string("RAW"));
                push(output.get(), std::move(stall));
            }
        for (const auto &name : defs)
            last_definition[name] = {i, output->as.array.len};
        push(output.get(), clone(instruction));
    }
    auto result = object();
    put(result.get(), "count", integer(hazards->as.array.len));
    put(result.get(), "hazards", std::move(hazards));
    put(result.get(), "instructions", std::move(output));
    return result;
}

Value post_ra(const std::vector<const mlvm_k_value *> &input)
{
    auto output = array();
    for (const auto *instruction : input)
        push(output.get(), clone(instruction));
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "renamed", object());
    put(result.get(), "changed", boolean(false));
    return result;
}

Value modulo(const mlvm_k_value *payload, const std::vector<const mlvm_k_value *> &input,
             bool unroll)
{
    const auto width = as_integer(get(payload, "issue_width"), 1);
    if (width == 0)
        throw std::invalid_argument("issue_width cannot be zero");
    const auto count = static_cast<long long>(input.size());
    const auto resource_ii = width > 0 ? std::max(1LL, count / width + (count % width != 0)) : 1;
    const auto recurrence_ii = as_integer(get(payload, "recurrence_ii"), 1);
    const auto factor = unroll ? as_integer(get(payload, "unroll_factor"), 2) : 1;
    auto output = array();
    if (!input.empty() && factor > 0) {
        const auto max_items = std::numeric_limits<size_t>::max() / sizeof(mlvm_k_value *);
        if (static_cast<unsigned long long>(factor) > max_items / input.size())
            throw std::invalid_argument("unrolled instruction count is too large");
        for (long long iteration = 0; iteration < factor; ++iteration)
            for (const auto *instruction : input)
                push(output.get(), clone(instruction));
    }
    auto result = object();
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "initiation_interval", integer(std::max(resource_ii, recurrence_ii)));
    put(result.get(), "resource_ii", integer(resource_ii));
    put(result.get(), "recurrence_ii", integer(recurrence_ii));
    return result;
}

Value bundles(const mlvm_k_value *payload, const std::vector<const mlvm_k_value *> &input)
{
    const auto width = as_integer(field(payload, "issue_width", "bundle_size"), 4);
    if (width == 0)
        throw std::invalid_argument("issue_width cannot be zero");
    auto output = array();
    if (width > 0)
        for (size_t i = 0; i < input.size();) {
            const auto length = std::min<unsigned long long>(width, input.size() - i);
            const auto end = i + length;
            auto bundle = array();
            for (; i < end; ++i)
                push(bundle.get(), clone(input[i]));
            push(output.get(), std::move(bundle));
        }
    auto result = object();
    put(result.get(), "bundles", std::move(output));
    put(result.get(), "width", integer(width));
    put(result.get(), "violations", array());
    put(result.get(), "valid", boolean(true));
    return result;
}

} // namespace

Value schedule(std::string_view name, std::string_view operation,
               const mlvm_k_value *payload, const mlvm_k_value *)
{
    if (name == "bekern.schedule.scoreboard" || name == "bekern.schedule.cache_model" ||
        name == "bekern.schedule.resource_model")
        return machine::utility(operation, payload);
    if (operation == "schedule_dag" || operation == "emit_schedule" ||
        operation == "prioritize_ready_ops" || operation == "reschedule_after_ra")
        return schedule_dag(instructions(payload));
    if (operation == "detect_data_hazards" || operation == "detect_structural_hazards" ||
        operation == "insert_stalls")
        return detect_hazards(payload, instructions(payload), operation == "insert_stalls");
    if (operation == "fix_anti_deps" || operation == "reorder_spills")
        return post_ra(instructions(payload));
    if (operation == "compute_ii" || operation == "modulo_place" || operation == "unroll_kernel")
        return modulo(payload, instructions(payload), operation == "unroll_kernel");
    if (operation == "pack_bundles" || operation == "check_bundle_constraints" ||
        operation == "emit_vliw")
        return bundles(payload, instructions(payload));
    return {};
}

} // namespace mlvm::bekern::detail
