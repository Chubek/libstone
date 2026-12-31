#include "execute.h"
#include "../extcc/dependency_graph.hpp"

#include <array>
#include <cstdint>
#include <limits>

namespace mlvm::ilkern::detail {
namespace {

using namespace records;

struct MemoryOrder {
    std::string_view c;
    std::string_view llvm;
};

constexpr MemoryOrder memory_orders[] = {
    {"relaxed", "monotonic"}, {"consume", ""}, {"acquire", "acquire"},
    {"release", "release"}, {"acq_rel", "acq_rel"}, {"seq_cst", "seq_cst"}
};

std::string_view memory_order(Node value)
{
    auto spelling = name(value, "memory order");
    if (spelling.starts_with("memory_order_"))
        spelling.remove_prefix(sizeof("memory_order_") - 1);
    for (const auto &order : memory_orders)
        if (spelling == order.c || (!order.llvm.empty() && spelling == order.llvm))
            return order.c;
    throw std::invalid_argument("unknown memory order: " + std::string(spelling));
}

bool valid_failure(std::string_view success, std::string_view failure)
{
    if (failure == "relaxed")
        return true;
    if (failure == "consume")
        return success == "consume" || success == "acquire" || success == "acq_rel" || success == "seq_cst";
    if (failure == "acquire")
        return success == "acquire" || success == "acq_rel" || success == "seq_cst";
    return failure == "seq_cst" && success == "seq_cst";
}

Value expand_rmw(Node source)
{
    const auto *instruction = require(get(source, "instruction"), MLVM_K_OBJECT, "RMW instruction");
    const auto opcode = name(get(instruction, "opcode"), "RMW opcode");
    if (opcode != "atomic_rmw")
        throw std::invalid_argument("expected an atomic_rmw instruction");
    const auto width = nonnegative(get(instruction, "bits"), "integer bit width");
    if (width != 8 && width != 16 && width != 32 && width != 64)
        throw Unavailable("RMW expansion supports only 8-, 16-, 32-, and 64-bit integer objects");
    const auto function = name(get(instruction, "operator"), "RMW operator");
    if (function != "add" && function != "sub" && function != "and" && function != "or" &&
        function != "xor" && function != "exchange")
        throw Unavailable("unsupported integer RMW operator");
    if (const auto *is_volatile = get(instruction, "volatile"))
        if (flag(is_volatile, "volatile"))
            throw Unavailable("volatile atomic RMW cannot be expanded into repeated accesses");
    const auto *address = get(instruction, "address");
    const auto *operand = get(instruction, "operand");
    if (!address || !operand || address->kind == MLVM_K_NULL || operand->kind == MLVM_K_NULL)
        throw std::invalid_argument("RMW requires address and operand");
    const auto *supplied_order = get(instruction, "order");
    const auto order = supplied_order ? memory_order(supplied_order) : "seq_cst";
    // This is an IR plan with symbolic SSA slots; it does not execute or
    // dereference the address. Successful CAS is the linearization point.
    auto load = wrap("opcode", string("atomic_load"));
    put(load.get(), "address", clone(address));
    put(load.get(), "bits", integer(width));
    put(load.get(), "order", string("relaxed"));
    put(load.get(), "out", string("expected"));
    auto compute = wrap("opcode", string(function == "exchange" ? "copy" : function));
    if (function != "exchange")
        put(compute.get(), "lhs", string("expected"));
    put(compute.get(), "rhs", clone(operand));
    put(compute.get(), "integer_wrap_bits", integer(width));
    put(compute.get(), "out", string("desired"));
    auto compare = wrap("opcode", string("cmpxchg"));
    put(compare.get(), "address", clone(address));
    put(compare.get(), "bits", integer(width));
    put(compare.get(), "expected", string("expected"));
    put(compare.get(), "desired", string("desired"));
    put(compare.get(), "order", string(order));
    put(compare.get(), "failure_order", string("relaxed"));
    put(compare.get(), "observed", string("observed"));
    if (const auto *scope = get(instruction, "scope")) {
        put(load.get(), "scope", string(name(scope, "memory scope")));
        put(compare.get(), "scope", clone(scope));
    }
    auto loop = array();
    push(loop.get(), std::move(compute));
    push(loop.get(), std::move(compare));
    auto result = wrap("initial", std::move(load));
    put(result.get(), "retry_loop", std::move(loop));
    auto failure = wrap("expected", string("observed"));
    put(failure.get(), "next", string("retry_loop"));
    put(result.get(), "on_failure", std::move(failure));
    put(result.get(), "on_success", wrap("return", string("expected")));
    return result;
}

Value atomics(std::string_view operation, Node source)
{
    if (operation == "canonicalize_memory_order")
        return wrap("order", string(memory_order(get(source, "order"))));
    if (operation == "expand_rmw")
        return expand_rmw(source);
    if (operation != "normalize_atomic_ops")
        return {};
    auto instructions = array();
    size_t count = 0;
    for (auto entry : sequence(get(source, "instructions"), "instructions")) {
        const auto opcode = name(get(entry, "opcode"), "opcode");
        auto output = clone(entry);
        const auto *order_value = get(entry, "order");
        if (opcode.starts_with("atomic_") || opcode == "cmpxchg") {
            std::string_view canonical = opcode;
            if (opcode == "atomic_compare_exchange")
                canonical = "cmpxchg";
            if (canonical != "atomic_load" && canonical != "atomic_store" &&
                canonical != "atomic_rmw" && canonical != "cmpxchg" && canonical != "atomic_fence")
                throw std::invalid_argument("unknown atomic opcode: " + std::string(opcode));
            const auto order = order_value ? memory_order(order_value) : "seq_cst";
            if ((canonical == "atomic_load" && (order == "release" || order == "acq_rel")) ||
                (canonical == "atomic_store" && order != "relaxed" && order != "release" && order != "seq_cst"))
                throw std::invalid_argument("memory order is invalid for this atomic opcode");
            put(output.get(), "opcode", string(canonical));
            put(output.get(), "order", string(order));
            const auto *failure_value = get(entry, "failure_order");
            if (canonical == "cmpxchg") {
                const auto failure = failure_value ? memory_order(failure_value) :
                    order == "acq_rel" ? "acquire" : order == "release" ? "relaxed" : order;
                if (!valid_failure(order, failure))
                    throw std::invalid_argument("invalid compare-exchange failure order");
                put(output.get(), "failure_order", string(failure));
            } else if (failure_value) {
                throw std::invalid_argument("failure_order is only valid on compare-exchange");
            }
            ++count;
        }
        push(instructions.get(), std::move(output));
    }
    auto result = clone(source);
    put(result.get(), "instructions", std::move(instructions));
    put(result.get(), "atomic_count", integer(count));
    return result;
}

Value barriers(std::string_view operation, Node source)
{
    if (operation != "place_barriers" && operation != "insert_fences" && operation != "hoist_safepoints")
        return {};

    const auto instructions = sequence(get(source, "instructions"), "instructions");
    if (operation == "hoist_safepoints") {
        auto output = array();
        std::vector<Node> pending_noops;
        size_t hoisted = 0;
        for (auto instruction : instructions) {
            const auto opcode = name(get(instruction, "opcode"), "instruction opcode");
            // Only a bare nop is known to have neither a control-flow role
            // nor operands or metadata that could express a GC constraint.
            if (opcode == "nop" && instruction->as.object.len == 1) {
                pending_noops.push_back(instruction);
                continue;
            }
            if (opcode == "safepoint" && !pending_noops.empty() && !get(instruction, "label")) {
                push(output.get(), clone(instruction));
                ++hoisted;
                continue;
            }
            for (auto noop : pending_noops)
                push(output.get(), clone(noop));
            pending_noops.clear();
            push(output.get(), clone(instruction));
        }
        for (auto noop : pending_noops)
            push(output.get(), clone(noop));
        auto result = wrap("instructions", std::move(output));
        put(result.get(), "hoisted", integer(hoisted));
        return result;
    }
    std::multimap<size_t, Value> insertions;
    for (auto site : sequence(get(source, "sites"), "sites")) {
        const auto index = nonnegative(get(site, "before"), "barrier insertion position");
        if (static_cast<unsigned long long>(index) > instructions.size())
            throw std::invalid_argument("barrier site is outside the instruction stream");
        auto instruction = object();
        if (operation == "insert_fences") {
            const auto order = memory_order(get(site, "order"));
            if (order == "relaxed" || order == "consume")
                throw std::invalid_argument("fences require acquire, release, acq_rel, or seq_cst");
            put(instruction.get(), "opcode", string("atomic_fence"));
            put(instruction.get(), "order", string(order));
        } else {
            put(instruction.get(), "opcode", string("barrier"));
            put(instruction.get(), "scope", string(name(get(site, "scope"), "barrier scope")));
        }
        insertions.emplace(static_cast<size_t>(index), std::move(instruction));
    }
    auto output = array();
    auto next = insertions.begin();
    for (size_t position = 0; position <= instructions.size(); ++position) {
        while (next != insertions.end() && next->first == position)
            push(output.get(), std::move((next++)->second));
        if (position < instructions.size()) {
            name(get(instructions[position], "opcode"), "instruction opcode");
            push(output.get(), clone(instructions[position]));
        }
    }
    auto result = clone(source);
    put(result.get(), "instructions", std::move(output));
    put(result.get(), "inserted", integer(insertions.size()));
    return result;
}

Value task_graph(std::string_view operation, Node source)
{
    if (operation != "build_task_graph" && operation != "schedule_ready_sets" &&
        operation != "balance_work_queues")
        return {};
    DependencyGraph graph(source, "tasks");
    graph.require_acyclic();
    if (operation == "build_task_graph")
        return graph.graph();
    if (operation == "schedule_ready_sets")
        return wrap("ready_sets", graph.ready_sets());

    const auto workers = nonnegative(get(source, "workers"), "workers");
    if (workers < 1 || workers > 128)
        throw std::invalid_argument("workers must be between 1 and 128");
    std::vector<long long> costs;
    for (auto task : graph.declarations)
        costs.push_back(nonnegative(get(task, "cost"), "task cost"));
    auto waves = array();
    for (auto layer : graph.layers) {
        std::stable_sort(layer.begin(), layer.end(), [&](size_t left, size_t right) {
            return costs[left] > costs[right];
        });
        std::vector<long long> loads(static_cast<size_t>(workers));
        std::vector<std::vector<size_t>> assigned(static_cast<size_t>(workers));
        for (auto task : layer) {
            const auto least = std::min_element(loads.begin(), loads.end());
            if (*least > std::numeric_limits<long long>::max() - costs[task])
                throw std::invalid_argument("worker cost overflow");
            assigned[static_cast<size_t>(least - loads.begin())].push_back(task);
            *least += costs[task];
        }
        auto queues = array();
        for (size_t worker = 0; worker < assigned.size(); ++worker) {
            auto queue = wrap("tasks", graph.ids(assigned[worker]));
            put(queue.get(), "worker", integer(worker));
            put(queue.get(), "cost", integer(loads[worker]));
            push(queues.get(), std::move(queue));
        }
        push(waves.get(), std::move(queues));
    }
    return wrap("waves", std::move(waves));
}

constexpr size_t trace_limit = 512;

std::array<size_t, 2> trace_edge(Node entry, size_t count, std::string_view label)
{
    const auto positions = sequence(entry, label, 2);
    if (positions.size() != 2)
        throw std::invalid_argument("event edge requires two positions");
    std::array<size_t, 2> edge{};
    for (size_t i = 0; i < edge.size(); ++i) {
        const auto position = nonnegative(positions[i], "event position");
        if (static_cast<unsigned long long>(position) >= count)
            throw std::invalid_argument("event edge references an unknown event");
        edge[i] = static_cast<size_t>(position);
    }
    return edge;
}

Value trace(Node source, bool races)
{
    sequence(get(source, "events"), "events", trace_limit);
    const char *error = nullptr;
    const auto payload = wrap("data", clone(source));
    auto *result = mlvm_concurrency_trace(races ? "detect_data_races" : "build_happens_before",
                                         payload.get(), nullptr, nullptr, &error);
    if (!result && error)
        throw std::invalid_argument(error);
    return owned(result);
}

Value infer_sync_edges(Node source)
{
    const auto events = sequence(get(source, "events"), "events", trace_limit);
    // Infer only mutex synchronization in an observed, total trace. Atomic
    // read-from relationships must be supplied by the trace producer.
    struct Mutex {
        long long owner = -1;
        size_t released_at;
    };
    std::map<std::string_view, Mutex> mutexes;
    auto sync = array();
    for (size_t position = 0; position < events.size(); ++position) {
        const auto thread = nonnegative(get(events[position], "thread"), "thread");
        const auto kind = text(get(events[position], "action"));
        if (kind != "acquire" && kind != "release")
            continue;
        auto &mutex = mutexes.try_emplace(name(get(events[position], "lock"), "lock"),
                                          Mutex{-1, events.size()}).first->second;
        if (kind == "release") {
            if (mutex.owner != thread)
                throw std::invalid_argument("mutex release does not match the acquired owner");
            mutex = {-1, position};
        } else {
            if (mutex.owner != -1)
                throw std::invalid_argument("mutex acquired while held");
            if (mutex.released_at != events.size() &&
                !mlvm_concurrency_append_pair(sync.get(), mutex.released_at, position))
                throw std::bad_alloc();
            mutex.owner = thread;
        }
    }
    return wrap("sync", std::move(sync));
}

Value happens_before(std::string_view operation, Node source)
{
    if (operation == "infer_sync_edges")
        return infer_sync_edges(source);
    if (operation != "summarize_ordering")
        return {};
    auto edges = trace(source, false);
    const auto count = get(source, "events")->as.array.len;
    const auto pairs = count > 1 ? count * (count - 1) / 2 : 0;
    auto result = wrap("ordered_count", integer(edges->as.array.len));
    put(result.get(), "event_count", integer(count));
    put(result.get(), "unordered_count", integer(pairs - edges->as.array.len));
    put(result.get(), "happens_before", std::move(edges));
    return result;
}

Value race_report(std::string_view operation, Node source)
{
    if (operation == "detect_ordering_hazards") {
        const auto edges = trace(source, false);
        const auto count = get(source, "events")->as.array.len;
        std::set<std::array<size_t, 2>> ordered;
        for (auto edge : items(edges.get()))
            ordered.insert(trace_edge(edge, count, "happens-before edge"));
        auto hazards = array();
        for (auto entry : sequence(get(source, "requires_order"), "requires_order")) {
            const auto [before, after] = trace_edge(entry, count, "required ordering edge");
            if (before == after)
                throw std::invalid_argument("required ordering must name two different events");
            if (!ordered.contains({before, after})) {
                auto hazard = wrap("edge", clone(entry));
                put(hazard.get(), "reason", string(ordered.contains({after, before}) ? "reversed" : "unordered"));
                push(hazards.get(), std::move(hazard));
            }
        }
        return wrap("hazards", std::move(hazards));
    }
    if (operation != "emit_race_report")
        return {};
    const auto races = trace(source, true);
    const auto events = sequence(get(source, "events"), "events", trace_limit);
    auto result = array();
    for (auto edge : items(races.get())) {
        const auto [first, second] = trace_edge(edge, events.size(), "race edge");
        auto report = wrap("events", clone(edge));
        put(report.get(), "location", clone(get(events[first], "location")));
        auto threads = array();
        push(threads.get(), clone(get(events[first], "thread")));
        push(threads.get(), clone(get(events[second], "thread")));
        put(report.get(), "threads", std::move(threads));
        push(result.get(), std::move(report));
    }
    return wrap("races", std::move(result));
}

Value critical_sections(std::string_view operation, Node source)
{
    if (operation != "identify_critical_sections" && operation != "split_lock_regions" &&
        operation != "estimate_contention")
        return {};
    const auto events = sequence(get(source, "events"), "events", trace_limit);
    // Reuse the observed mutex-trace checker, including ownership and release
    // validation, before classifying regions or estimating contention.
    infer_sync_edges(source);
    using Lock = std::string_view;
    struct Active {
        long long thread;
        size_t begin;
    };
    struct Usage {
        std::set<long long> threads;
        size_t waits = 0;
    };
    struct ThreadState {
        std::set<Lock> held;
        mlvm_k_value *segment = nullptr;
    };
    std::map<Lock, Active> active;
    std::map<Lock, Usage> usage;
    std::map<long long, ThreadState> threads;
    auto sections = array();
    auto segments = array();
    for (size_t position = 0; position < events.size(); ++position) {
        const auto *event = events[position];
        const auto thread = nonnegative(get(event, "thread"), "thread");
        const auto action = text(get(event, "action"));
        auto &state = threads[thread];
        if (action == "acquire" || action == "release") {
            const auto lock = name(get(event, "lock"), "lock");
            state.segment = nullptr;
            if (action == "acquire") {
                state.held.insert(lock);
                active.emplace(lock, Active{thread, position});
                usage[lock].threads.insert(thread);
            } else {
                const auto found = active.find(lock);
                auto region = wrap("lock", string(lock));
                put(region.get(), "thread", integer(thread));
                put(region.get(), "acquire", integer(found->second.begin));
                put(region.get(), "release", integer(position));
                push(sections.get(), std::move(region));
                active.erase(found);
                state.held.erase(lock);
            }
            continue;
        }
        if (action == "wait") {
            const auto lock = name(get(event, "lock"), "lock");
            const auto owner = active.find(lock);
            if (owner == active.end() || owner->second.thread == thread)
                throw std::invalid_argument("mutex wait must identify a lock held by another thread");
            ++usage[lock].waits;
        }
        if (state.held.empty() || operation != "split_lock_regions")
            continue;
        if (!state.segment) {
            auto segment = wrap("thread", integer(thread));
            auto locks = array();
            for (auto lock : state.held)
                push(locks.get(), string(lock));
            put(segment.get(), "locks", std::move(locks));
            auto indices = array();
            state.segment = indices.get();
            put(segment.get(), "events", std::move(indices));
            push(segments.get(), std::move(segment));
        }
        push(state.segment, integer(position));
    }
    if (!active.empty())
        throw std::invalid_argument("critical-section analysis requires a complete lock trace");
    if (operation == "identify_critical_sections")
        return wrap("sections", std::move(sections));
    if (operation == "split_lock_regions")
        return wrap("regions", std::move(segments));
    auto report = array();
    for (const auto &[lock, use] : usage) {
        auto entry = wrap("lock", string(lock));
        put(entry.get(), "distinct_owners", integer(use.threads.size()));
        put(entry.get(), "waits", integer(use.waits));
        put(entry.get(), "shared", boolean(use.threads.size() > 1));
        push(report.get(), std::move(entry));
    }
    return wrap("contention", std::move(report));
}

using ScheduleMask = uint32_t;

struct ScheduleModel {
    std::vector<ScheduleMask> predecessors;
    std::vector<std::array<size_t, 2>> dependent;

    explicit ScheduleModel(Node source)
    {
        const auto events = sequence(get(source, "events"), "events", 16);
        predecessors.resize(events.size());
        const auto edges = trace(source, false);
        for (auto edge : items(edges.get())) {
            const auto [before, after] = trace_edge(edge, events.size(), "happens-before edge");
            predecessors[after] |= ScheduleMask{1} << before;
        }
        std::set<std::array<size_t, 2>> commute;
        if (const auto *pairs = get(source, "commutes")) {
            for (auto edge : sequence(pairs, "commutes", 120)) {
                auto pair = trace_edge(edge, events.size(), "commuting pair");
                if (pair[0] == pair[1] ||
                    (predecessors[pair[0]] & (ScheduleMask{1} << pair[1])) ||
                    (predecessors[pair[1]] & (ScheduleMask{1} << pair[0])))
                    throw std::invalid_argument("ordered or identical events cannot commute");
                if (pair[1] < pair[0])
                    std::swap(pair[0], pair[1]);
                commute.insert(pair);
            }
        }
        for (size_t left = 0; left < events.size(); ++left)
            for (size_t right = left + 1; right < events.size(); ++right)
                if (!commute.contains({left, right}))
                    dependent.push_back({left, right});
    }

    bool ready(size_t event, ScheduleMask completed) const
    {
        return !(completed & (ScheduleMask{1} << event)) && !(predecessors[event] & ~completed);
    }
};

Value interleavings(std::string_view operation, Node source)
{
    if (operation != "enumerate_interleavings" && operation != "prune_equivalent_orders" &&
        operation != "compress_schedule_space")
        return {};
    const ScheduleModel model(source);
    if (operation == "enumerate_interleavings") {
        const auto *limit_input = get(source, "limit");
        const auto limit = limit_input ? nonnegative(limit_input, "schedule limit") : 256;
        if (limit == 0 || limit > 4096)
            throw std::invalid_argument("schedule limit must be between 1 and 4096");
        auto schedules = array();
        std::vector<size_t> prefix;
        bool truncated = false;
        const auto enumerate = [&](auto &&self, ScheduleMask completed) -> void {
            if (prefix.size() == model.predecessors.size()) {
                if (schedules->as.array.len == static_cast<size_t>(limit)) {
                    truncated = true;
                    return;
                }
                auto schedule = array();
                for (auto event : prefix)
                    push(schedule.get(), integer(event));
                push(schedules.get(), std::move(schedule));
                return;
            }
            for (size_t event = 0; event < model.predecessors.size() && !truncated; ++event) {
                if (model.ready(event, completed)) {
                    prefix.push_back(event);
                    self(self, completed | (ScheduleMask{1} << event));
                    prefix.pop_back();
                }
            }
        };
        enumerate(enumerate, 0);
        auto result = wrap("schedules", std::move(schedules));
        put(result.get(), "truncated", boolean(truncated));
        return result;
    }
    // For permutations of the same distinct events, the ordering of every
    // non-commuting pair identifies the equivalence class under adjacent swaps.
    std::map<std::vector<bool>, size_t> classes;
    std::vector<Node> representatives;
    std::vector<size_t> counts;
    for (auto schedule : sequence(get(source, "schedules"), "schedules")) {
        const auto order = sequence(schedule, "schedule", 16);
        if (order.size() != model.predecessors.size())
            throw std::invalid_argument("schedule must contain every event exactly once");
        std::array<size_t, 16> positions{};
        ScheduleMask completed = 0;
        for (size_t position = 0; position < order.size(); ++position) {
            const auto event = nonnegative(order[position], "schedule event");
            if (static_cast<unsigned long long>(event) >= order.size() || !model.ready(event, completed))
                throw std::invalid_argument("schedule repeats an event or violates happens-before");
            positions[static_cast<size_t>(event)] = position;
            completed |= ScheduleMask{1} << event;
        }
        std::vector<bool> signature;
        for (const auto [left, right] : model.dependent)
            signature.push_back(positions[left] < positions[right]);
        const auto [found, inserted] = classes.emplace(std::move(signature), classes.size());
        if (inserted) {
            representatives.push_back(schedule);
            counts.push_back(0);
        }
        ++counts[found->second];
    }
    auto result = array();
    for (size_t index = 0; index < representatives.size(); ++index) {
        auto schedule = clone(representatives[index]);
        if (operation == "compress_schedule_space") {
            schedule = wrap("representative", std::move(schedule));
            put(schedule.get(), "count", integer(counts[index]));
        }
        push(result.get(), std::move(schedule));
    }
    return wrap(operation == "compress_schedule_space" ? "classes" : "schedules", std::move(result));
}

Value parallel_region(std::string_view operation, Node source)
{
    if (operation != "extract_parallel_regions" && operation != "outline_parallel_blocks" &&
        operation != "annotate_spawn_points")
        return {};
    const auto instructions = sequence(get(source, "instructions"), "instructions");
    struct Region {
        std::string_view id;
        size_t begin;
        size_t end;
        size_t depth;
    };
    std::set<std::string_view> names;
    std::vector<size_t> open;
    std::vector<Region> regions;
    for (size_t position = 0; position < instructions.size(); ++position) {
        const auto opcode = name(get(instructions[position], "opcode"), "instruction opcode");
        if (opcode == "parallel_begin") {
            const auto id = name(get(instructions[position], "id"), "parallel region id");
            if (!names.insert(id).second)
                throw std::invalid_argument("duplicate parallel region id");
            regions.push_back({id, position, instructions.size(), open.size()});
            open.push_back(regions.size() - 1);
        } else if (opcode == "parallel_end") {
            const auto id = name(get(instructions[position], "id"), "parallel region id");
            if (open.empty() || id != regions[open.back()].id)
                throw std::invalid_argument("parallel region end does not match the innermost open region");
            regions[open.back()].end = position;
            open.pop_back();
        }
    }
    if (!open.empty())
        throw std::invalid_argument("unterminated parallel region");
    auto output = array();
    if (operation == "annotate_spawn_points") {
        auto annotated = clone(get(source, "instructions"));
        for (const auto &region : regions) {
            auto *marker = annotated->as.array.items[region.begin];
            put(marker, "join_index", integer(region.end));
            put(marker, "region_depth", integer(region.depth));
        }
        return wrap("instructions", std::move(annotated));
    }
    for (const auto &region : regions) {
        auto record = wrap("id", string(region.id));
        put(record.get(), "spawn_index", integer(region.begin));
        put(record.get(), "join_index", integer(region.end));
        if (operation == "outline_parallel_blocks") {
            if (region.depth != 0)
                throw Unavailable("parallel outlining supports only unnested regions");
            const auto *marker = instructions[region.begin];
            const auto *captures = get(marker, "captures");
            const auto *outputs = get(marker, "outputs");
            for (auto list : {captures, outputs}) {
                std::set<std::string_view> values;
                for (auto entry : sequence(list, "region captures or outputs"))
                    if (!values.insert(name(entry, "live value")).second)
                        throw std::invalid_argument("duplicate capture or output");
            }
            put(record.get(), "captures", clone(captures));
            put(record.get(), "outputs", clone(outputs));
            auto body = array();
            for (size_t position = region.begin + 1; position < region.end; ++position)
                push(body.get(), clone(instructions[position]));
            put(record.get(), "body", std::move(body));
        }
        push(output.get(), std::move(record));
    }
    return wrap(operation == "outline_parallel_blocks" ? "outlined_blocks" : "regions", std::move(output));
}

} // namespace

Value concurrency_operations(std::string_view kernel, std::string_view operation, const mlvm_k_value *source)
{
    if (kernel == "atomic_normalization")
        return atomics(operation, source);
    if (kernel == "barrier_placement")
        return barriers(operation, source);
    if (kernel == "task_graph")
        return task_graph(operation, source);
    if (kernel == "happens_before")
        return happens_before(operation, source);
    if (kernel == "race_detection")
        return race_report(operation, source);
    if (kernel == "critical_sections")
        return critical_sections(operation, source);
    if (kernel == "interleaving_model")
        return interleavings(operation, source);
    if (kernel == "parallel_region")
        return parallel_region(operation, source);
    return {};
}

} // namespace mlvm::ilkern::detail
