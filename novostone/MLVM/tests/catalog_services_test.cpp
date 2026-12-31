#include "MLVM/ir/compiler.h"
#include "../ffi/service_records.hpp"

#include <cassert>
#include <initializer_list>

namespace {

using namespace mlvm::ilkern::detail;
using namespace mlvm::ilkern::detail::records;

struct Field {
    std::string_view key;
    Value value;
};

template<typename... Fields>
Value record(Fields... fields)
{
    auto result = object();
    (put(result.get(), fields.key, std::move(fields.value)), ...);
    return result;
}

template<typename... Values>
Value list(Values... values)
{
    auto result = array();
    (push(result.get(), std::move(values)), ...);
    return result;
}

Value strings(std::initializer_list<std::string_view> values)
{
    auto result = array();
    for (auto value : values)
        push(result.get(), string(value));
    return result;
}

Node member(Node value, std::string_view key)
{
    const auto *result = get(value, key);
    assert(result);
    return result;
}

Node element(Node value, size_t index)
{
    assert(value && value->kind == MLVM_K_ARRAY && index < value->as.array.len);
    return value->as.array.items[index];
}

long long number(Node value)
{
    assert(value && value->kind == MLVM_K_INTEGER);
    return value->as.integer;
}

bool truth(Node value)
{
    assert(value && value->kind == MLVM_K_BOOL);
    return value->as.boolean;
}

Value invoke(const char *kernel, const char *operation, Node payload, std::string_view expected = {})
{
    const auto options = wrap("operation", string(operation));
    auto envelope = owned(mlvm_ilkern_run(kernel, payload, options.get()));
    const auto *result = member(envelope.get(), "result");
    if (!expected.empty()) {
        assert(text(member(result, "status")) == "error");
        assert(text(member(element(member(result, "diagnostics"), 0), "code")) == expected);
        return {};
    }
    assert(text(member(result, "status")) == "ok");
    return clone(member(result, "value"));
}

Value invoke(const char *kernel, const char *operation, Value input, std::string_view expected = {})
{
    return invoke(kernel, operation, input.get(), expected);
}

Value wrapped(const char *kernel, const char *operation, Node input, std::string_view routed_operation)
{
    const auto result = invoke(kernel, operation, input);
    assert(text(member(result.get(), "routed_operation")) == routed_operation);
    return clone(member(result.get(), "value"));
}

Value event(long long thread, std::string_view action = {}, std::string_view lock = {})
{
    auto result = wrap("thread", integer(thread));
    if (!action.empty())
        put(result.get(), "action", string(action));
    if (!lock.empty())
        put(result.get(), "lock", string(lock));
    return result;
}

void concurrency()
{
    constexpr auto atomics = "langsys.concurrency.atomic_normalization";
    const auto atomic = wrap("instructions", list(
        wrap("opcode", string("atomic_load")),
        record(Field{"opcode", string("atomic_compare_exchange")}, Field{"order", string("memory_order_acq_rel")})));
    const auto normalized = invoke(atomics, "normalize_atomic_ops", atomic.get());
    assert(number(member(normalized.get(), "atomic_count")) == 2);
    assert(text(member(element(member(normalized.get(), "instructions"), 1), "failure_order")) == "acquire");
    assert(number(member(wrapped("ilkern.concurrency", "normalize_atomics", atomic.get(),
                                 "normalize_atomic_ops").get(), "atomic_count")) == 2);
    const auto order = invoke(atomics, "canonicalize_memory_order", wrap("order", string("monotonic")));
    assert(text(member(order.get(), "order")) == "relaxed");
    invoke(atomics, "normalize_atomic_ops",
           wrap("instructions", list(record(Field{"opcode", string("atomic_store")},
                                           Field{"order", string("acquire")}))), "invalid-input");
    const auto rmw = wrap("instruction", record(Field{"opcode", string("atomic_rmw")},
        Field{"operator", string("add")}, Field{"bits", integer(32)}, Field{"address", string("%p")},
        Field{"operand", integer(2)}, Field{"order", string("acq_rel")}));
    const auto expansion = invoke(atomics, "expand_rmw", rmw.get());
    const auto *compare = element(member(expansion.get(), "retry_loop"), 1);
    assert(text(member(compare, "opcode")) == "cmpxchg" && text(member(compare, "order")) == "acq_rel");
    assert(text(member(member(expansion.get(), "on_failure"), "expected")) == "observed");

    constexpr auto barriers = "langsys.concurrency.barrier_placement";
    auto barrier_site = record(Field{"before", integer(0)}, Field{"scope", string("team")},
                               Field{"order", string("memory_order_release")});
    const auto synchronization = record(Field{"instructions", list(wrap("opcode", string("work")))},
                                        Field{"sites", list(std::move(barrier_site))});
    const auto abstract_barriers = invoke(barriers, "place_barriers", synchronization.get());
    const auto fences = invoke(barriers, "insert_fences", synchronization.get());
    assert(text(member(element(member(abstract_barriers.get(), "instructions"), 0), "scope")) == "team");
    assert(text(member(element(member(fences.get(), "instructions"), 0), "order")) == "release");
    assert(number(member(wrapped("ilkern.concurrency", "place_barriers", synchronization.get(),
                                 "place_barriers").get(), "inserted")) == 1);
    const auto hoisted = invoke(barriers, "hoist_safepoints", wrap("instructions", list(
        wrap("opcode", string("nop")), wrap("opcode", string("safepoint")),
        record(Field{"opcode", string("nop")}, Field{"label", string("target")}),
        wrap("opcode", string("safepoint")))));
    assert(number(member(hoisted.get(), "hoisted")) == 1);
    assert(text(member(element(member(hoisted.get(), "instructions"), 0), "opcode")) == "safepoint");

    constexpr auto tasks = "langsys.concurrency.task_graph";
    const auto work = wrap("tasks", list(record(Field{"id", string("b")}, Field{"cost", integer(4)},
                                                Field{"depends_on", strings({"a"})}),
                                         record(Field{"id", string("a")}, Field{"cost", integer(3)}),
                                         record(Field{"id", string("c")}, Field{"cost", integer(7)})));
    put(work.get(), "workers", integer(2));
    const auto graph = invoke(tasks, "build_task_graph", work.get());
    assert(text(element(element(member(graph.get(), "edges"), 0), 0)) == "a");
    assert(text(element(element(member(graph.get(), "edges"), 0), 1)) == "b");
    const auto ready = invoke(tasks, "schedule_ready_sets", work.get());
    assert(text(element(element(member(ready.get(), "ready_sets"), 1), 0)) == "b");
    const auto queues = invoke(tasks, "balance_work_queues", work.get());
    assert(number(member(element(element(member(queues.get(), "waves"), 0), 0), "cost")) == 7);
    wrapped("ilkern.concurrency", "build_task_graph", work.get(), "build_task_graph");
    invoke(tasks, "build_task_graph", wrap("tasks", list(record(Field{"id", string("a")},
           Field{"depends_on", strings({"a"})}))), "invalid-input");

    constexpr auto hb = "langsys.concurrency.happens_before";
    constexpr auto races = "langsys.concurrency.race_detection";
    constexpr auto locks = "langsys.concurrency.critical_sections";
    const auto lock_trace = wrap("events", list(event(0, "acquire", "m"), event(0), event(1, "wait", "m"),
        event(0, "release", "m"), event(1, "acquire", "m"), event(1, "release", "m")));
    const auto inferred = invoke(hb, "infer_sync_edges", lock_trace.get());
    const auto *edge = element(member(inferred.get(), "sync"), 0);
    assert(number(element(edge, 0)) == 3 && number(element(edge, 1)) == 4);
    const auto regions = invoke(locks, "identify_critical_sections", lock_trace.get());
    assert(number(member(element(member(regions.get(), "sections"), 0), "release")) == 3);
    const auto split = invoke(locks, "split_lock_regions", lock_trace.get());
    assert(number(element(member(element(member(split.get(), "regions"), 0), "events"), 0)) == 1);
    const auto contention = invoke(locks, "estimate_contention", lock_trace.get());
    assert(number(member(element(member(contention.get(), "contention"), 0), "waits")) == 1);

    put(lock_trace.get(), "sync", clone(member(inferred.get(), "sync")));
    const auto summary = invoke(hb, "summarize_ordering", lock_trace.get());
    assert(number(member(summary.get(), "ordered_count")) == 12);
    put(lock_trace.get(), "requires_order", list(list(integer(4), integer(3)), list(integer(3), integer(4))));
    const auto hazards = invoke(races, "detect_ordering_hazards", lock_trace.get());
    assert(text(member(element(member(hazards.get(), "hazards"), 0), "reason")) == "reversed");
    wrapped("ilkern.concurrency", "build_happens_before", lock_trace.get(), "build_happens_before");
    const auto accesses = wrap("events", list(
        record(Field{"thread", integer(0)}, Field{"location", string("x")}, Field{"write", boolean(true)}),
        record(Field{"thread", integer(1)}, Field{"location", string("x")}, Field{"write", boolean(false)})));
    const auto race_report = invoke(races, "emit_race_report", accesses.get());
    assert(text(member(element(member(race_report.get(), "races"), 0), "location")) == "x");
    wrapped("ilkern.concurrency", "detect_races", accesses.get(), "detect_data_races");

    constexpr auto schedules = "langsys.concurrency.interleaving_model";
    auto independent = record(Field{"events", list(event(0), event(1))},
                              Field{"commutes", list(list(integer(0), integer(1)))});
    const auto enumerated = invoke(schedules, "enumerate_interleavings", independent.get());
    assert(!truth(member(enumerated.get(), "truncated")));
    assert(member(enumerated.get(), "schedules")->as.array.len == 2);
    put(independent.get(), "limit", integer(1));
    assert(truth(member(invoke(schedules, "enumerate_interleavings", independent.get()).get(), "truncated")));
    put(independent.get(), "schedules", clone(member(enumerated.get(), "schedules")));
    const auto pruned = invoke(schedules, "prune_equivalent_orders", independent.get());
    const auto compressed = invoke(schedules, "compress_schedule_space", independent.get());
    assert(member(pruned.get(), "schedules")->as.array.len == 1);
    assert(number(member(element(member(compressed.get(), "classes"), 0), "count")) == 2);

    constexpr auto parallel = "langsys.concurrency.parallel_region";
    const auto program = wrap("instructions", list(
        record(Field{"opcode", string("parallel_begin")}, Field{"id", string("region")},
               Field{"captures", strings({"base"})}, Field{"outputs", strings({"sum"})}),
        wrap("opcode", string("add")),
        record(Field{"opcode", string("parallel_end")}, Field{"id", string("region")})));
    const auto regions_found = invoke(parallel, "extract_parallel_regions", program.get());
    assert(number(member(element(member(regions_found.get(), "regions"), 0), "join_index")) == 2);
    const auto outlined = invoke(parallel, "outline_parallel_blocks", program.get());
    const auto *block = element(member(outlined.get(), "outlined_blocks"), 0);
    assert(text(member(element(member(block, "body"), 0), "opcode")) == "add");
    assert(text(element(member(block, "captures"), 0)) == "base");
    const auto annotated = invoke(parallel, "annotate_spawn_points", program.get());
    assert(number(member(element(member(annotated.get(), "instructions"), 0), "join_index")) == 2);
}

Value abi_input(Value data)
{
    put(data.get(), "target_abi", string("amd64-sysv"));
    return data;
}

Value foreign_type(std::string_view type_name, std::string_view type)
{
    return record(Field{"name", string(type_name)}, Field{"type", string(type)});
}

void ffi()
{
    constexpr auto abi = "langsys.ffi.abi_lowering";
    auto arguments = list(foreign_type("fp", "f64"));
    for (const auto *id : {"a", "b", "c", "d", "e", "f", "g"})
        push(arguments.get(), foreign_type(id, "u32"));
    const auto signature = abi_input(wrap("arguments", std::move(arguments)));
    const auto classes = invoke(abi, "classify_arguments", signature.get());
    assert(text(member(element(member(classes.get(), "arguments"), 0), "class")) == "SSE");
    wrapped("ilkern.ffi", "lower_abi", signature.get(), "classify_arguments");
    const auto registers = invoke(abi, "assign_registers", signature.get());
    assert(text(member(member(registers.get(), "locations"), "fp")) == "xmm0");
    assert(text(member(member(registers.get(), "locations"), "a")) == "rdi");
    const auto stack = invoke(abi, "layout_stack", signature.get());
    assert(number(member(stack.get(), "argument_bytes")) == 8);
    assert(number(member(stack.get(), "stack_size")) == 16);
    assert(number(member(member(element(member(stack.get(), "stack_arguments"), 0), "location"),
                         "stack_offset")) == 0);
    const auto returned = invoke(abi, "lower_return", abi_input(wrap("return_type", string("i32"))));
    assert(text(member(returned.get(), "register")) == "rax");

    constexpr auto type_mapping = "langsys.ffi.ffi_type_mapping";
    constexpr auto marshal = "langsys.ffi.call_marshalling";
    const auto pair_type = record(Field{"kind", string("struct")},
                                  Field{"fields", list(foreign_type("small", "u8"), foreign_type("wide", "i32"))});
    const auto mapped = invoke(type_mapping, "map_struct", abi_input(wrap("type", clone(pair_type.get()))));
    const auto *layout = member(mapped.get(), "ffi_type");
    assert(number(member(layout, "size")) == 8);
    assert(number(member(element(member(layout, "fields"), 1), "offset")) == 4);
    const auto comparison = invoke(type_mapping, "validate_compatibility",
        abi_input(record(Field{"type", clone(pair_type.get())}, Field{"foreign_type", clone(layout)})));
    assert(truth(member(comparison.get(), "compatible")));
    auto invalid_layout = clone(layout);
    put(get(invalid_layout.get(), "fields")->as.array.items[1], "offset", integer(1));
    invoke(type_mapping, "map_struct", abi_input(wrap("type", std::move(invalid_layout))), "invalid-input");
    const auto pointer = invoke(type_mapping, "map_pointer",
        abi_input(wrap("type", record(Field{"kind", string("ptr")}, Field{"to", string("i8")}))));
    assert(number(member(member(pointer.get(), "ffi_type"), "size")) == 8);
    const auto primitive = invoke(type_mapping, "map_primitive", abi_input(wrap("type", string("bool"))));
    assert(number(member(member(primitive.get(), "ffi_type"), "size")) == 1);

    const auto pair_value = record(Field{"small", integer(5)}, Field{"wide", integer(-2)});
    const auto aggregate = record(Field{"type", clone(pair_type.get())}, Field{"value", clone(pair_value.get())});
    const auto converted = invoke(marshal, "convert_aggregate", abi_input(clone(aggregate.get())));
    assert(number(element(member(converted.get(), "bytes"), 0)) == 5);
    assert(number(element(member(converted.get(), "bytes"), 1)) == 0);
    assert(number(element(member(converted.get(), "bytes"), 4)) == 254);
    const auto decoded = invoke(marshal, "unpack_results", abi_input(record(
        Field{"type", clone(layout)}, Field{"bytes", clone(member(converted.get(), "bytes"))})));
    assert(number(member(member(decoded.get(), "value"), "wide")) == -2);
    const auto call = abi_input(wrap("arguments", list(clone(aggregate.get()))));
    const auto packed = invoke(marshal, "pack_arguments", call.get());
    assert(member(element(member(packed.get(), "arguments"), 0), "bytes")->as.array.len == 8);
    wrapped("ilkern.ffi", "marshal_call", call.get(), "pack_arguments");
    const auto scalar = invoke(marshal, "convert_scalars",
        abi_input(record(Field{"type", string("i16")}, Field{"value", integer(-2)})));
    assert(number(element(member(scalar.get(), "bytes"), 1)) == 255);
    invoke(marshal, "convert_scalars", abi_input(record(Field{"type", string("u8")}, Field{"value", integer(256)})),
           "invalid-input");
    invoke(marshal, "convert_scalars", abi_input(record(Field{"type", string("ptr")}, Field{"value", integer(1)})),
           "invalid-input");

    constexpr auto variadics = "langsys.ffi.variadic_adapter";
    const auto variadic_call = abi_input(record(Field{"fixed_count", integer(1)}, Field{"arguments", list(
        record(Field{"type", string("u8")}, Field{"value", integer(8)}),
        record(Field{"type", string("bool")}, Field{"value", boolean(true)}),
        record(Field{"type", string("f32")}, Field{"value", owned(mlvm_k_number(0.1))}))}));
    const auto promoted = invoke(variadics, "promote_arguments", variadic_call.get());
    assert(text(member(element(member(promoted.get(), "arguments"), 0), "type")) == "u8");
    assert(number(member(element(member(promoted.get(), "arguments"), 1), "value")) == 1);
    assert(text(member(element(member(promoted.get(), "arguments"), 2), "type")) == "f64");
    wrapped("ilkern.ffi", "adapt_variadic", variadic_call.get(), "promote_arguments");
    const auto format = abi_input(record(Field{"format", string("%.*s %#llx %f %%")},
        Field{"argument_types", strings({"i32", "ptr", "u64", "f64"})}));
    assert(truth(member(invoke(variadics, "validate_format", format.get()).get(), "valid")));
    put(format.get(), "argument_types", strings({"i32", "ptr", "i64", "f32"}));
    const auto invalid_format = invoke(variadics, "validate_format", format.get());
    assert(number(element(member(invalid_format.get(), "mismatched_arguments"), 0)) == 2);
    put(format.get(), "format", string("%#s"));
    invoke(variadics, "validate_format", format.get(), "invalid-input");

    constexpr auto exceptions = "langsys.ffi.foreign_exception";
    const auto translation = record(Field{"code", integer(42)}, Field{"exception", string("failed")});
    const auto errors = record(Field{"code", integer(42)}, Field{"exception", string("failed")},
                               Field{"errors", list(clone(translation.get()))});
    assert(number(member(invoke(exceptions, "encode_exception", errors.get()).get(), "code")) == 42);
    assert(text(member(invoke(exceptions, "decode_error", errors.get()).get(), "exception")) == "failed");

    constexpr auto symbols = "langsys.ffi.native_symbol";
    const auto exported = record(Field{"name", string("f")}, Field{"version", string("V1")},
                                 Field{"default", boolean(true)}, Field{"visibility", string("protected")});
    const auto names = record(Field{"symbol", string("f")}, Field{"library_manifest",
        record(Field{"id", string("math")}, Field{"symbols", list(clone(exported.get()))})});
    const auto binding = invoke(symbols, "lookup_symbol", names.get());
    assert(text(member(binding.get(), "library")) == "math");
    assert(text(member(binding.get(), "version")) == "V1");
    wrapped("ilkern.ffi", "lookup_symbol", names.get(), "lookup_symbol");
    put(names.get(), "version", string("V1"));
    assert(truth(member(invoke(symbols, "check_version", names.get()).get(), "compatible")));
    assert(truth(member(invoke(symbols, "apply_visibility", names.get()).get(), "visible")));
    put(names.get(), "version", string("V2"));
    assert(!truth(member(invoke(symbols, "check_version", names.get()).get(), "compatible")));
    invoke("ilkern.ffi", "bridge_callback", object(), "unimplemented-operation");
    for (const auto *operation : {"emit_trampoline", "enter_runtime", "marshal_callback", "leave_runtime"})
        invoke("langsys.ffi.callback_bridge", operation, object(), "unimplemented-operation");
    for (const auto *operation : {"capture_environment", "emit_entry", "adapt_receiver", "release_environment"})
        invoke("langsys.ffi.closure_conversion", operation, object(), "unimplemented-operation");
    for (const auto *operation : {"install_personality", "build_landing_pad"})
        invoke(exceptions, operation, object(), "unimplemented-operation");
    invoke(symbols, "bind_address", object(), "unimplemented-operation");
}

void extcc()
{
    constexpr auto phases = "langsys.extcc.xphase";
    const auto phase = record(Field{"id", string("codegen")}, Field{"depends_on", strings({"check"})});
    const auto phase_input = record(Field{"phase", clone(phase.get())},
        Field{"phases", list(wrap("id", string("check")), wrap("id", string("parse")))});
    auto registry = invoke(phases, "register_phase", phase_input.get());
    const auto graph = invoke(phases, "compute_phase_graph", registry.get());
    assert(text(element(element(member(graph.get(), "edges"), 0), 1)) == "codegen");
    const auto schedule = invoke(phases, "schedule_phases", registry.get());
    assert(text(element(member(schedule.get(), "schedule"), 2)) == "codegen");
    const auto batches = invoke(phases, "parallelize_independent", registry.get());
    assert(element(member(batches.get(), "batches"), 0)->as.array.len == 2);
    put(registry.get(), "states", wrap("check", string("completed")));
    const auto status = invoke(phases, "report_phase_status", registry.get());
    assert(text(element(member(status.get(), "ready"), 1)) == "codegen");
    put(registry.get(), "timings", list(record(Field{"id", string("codegen")}, Field{"start_ns", integer(4)},
                                               Field{"end_ns", integer(9)})));
    const auto timing = invoke(phases, "record_phase_timing", registry.get());
    assert(number(member(timing.get(), "total_work_ns")) == 5);
    auto cyclic = wrap("phases", list(record(Field{"id", string("cycle")},
                                             Field{"depends_on", strings({"cycle"})})));
    assert(truth(member(invoke(phases, "detect_phase_cycles", cyclic.get()).get(), "has_cycle")));
    invoke(phases, "schedule_phases", cyclic.get(), "invalid-input");
    const auto pipeline = record(Field{"data", wrap("data", strings({"b", "a"}))},
        Field{"phases", list(record(Field{"id", string("summarize")}, Field{"stage",
            record(Field{"module", string("langsys.support.lattice_ops")},
                   Field{"operation", string("check_partial_order")},
                   Field{"data", record(Field{"left", strings({"a"})}, Field{"right", strings({"a", "b"})})})}))});
    const auto executed = invoke(phases, "apply_extension_phases", wrap("data", clone(pipeline.get())));
    assert(truth(member(executed.get(), "composed")));
    assert(truth(member(executed.get(), "data")));
    assert(text(member(element(member(executed.get(), "stages"), 0), "status")) == "ok");

    constexpr auto weaving = "langsys.extcc.xweave";
    const auto passes = record(Field{"passes", list(record(Field{"id", string("produce")},
        Field{"writes", strings({"symbol"})}, Field{"extension", string("producer")}))},
        Field{"pass", record(Field{"id", string("consume")}, Field{"reads", strings({"symbol"})})});
    auto pass_registry = invoke(weaving, "register_pass", passes.get());
    const auto conflicts = invoke(weaving, "detect_pass_conflicts", pass_registry.get());
    assert(text(element(member(element(member(conflicts.get(), "conflicts"), 0), "resources"), 0)) == "symbol");
    invoke(weaving, "weave_extension_passes", pass_registry.get(), "invalid-input");
    put(get(pass_registry.get(), "passes")->as.array.items[1], "depends_on", strings({"produce"}));
    assert(truth(member(invoke(weaving, "validate_pass_graph", pass_registry.get()).get(), "valid")));
    assert(text(element(member(invoke(weaving, "resolve_pass_order", pass_registry.get()).get(), "schedule"), 1))
           == "consume");
    assert(member(invoke(weaving, "schedule_weave", pass_registry.get()).get(), "batches")->as.array.len == 2);
    assert(member(member(invoke(weaving, "weave_extension_passes", pass_registry.get()).get(), "graph"),
                  "edges")->as.array.len == 1);
    put(pass_registry.get(), "sequences", record(Field{"lower", strings({"produce", "tail"})},
                                                 Field{"tail", strings({"consume"})}));
    put(pass_registry.get(), "sequence", strings({"lower"}));
    const auto inlined = invoke(weaving, "inline_pass_sequences", pass_registry.get());
    assert(text(element(member(inlined.get(), "passes"), 1)) == "consume");
    put(pass_registry.get(), "sequence", strings({"tail"}));
    invoke(weaving, "inline_pass_sequences", pass_registry.get(), "invalid-input");
    put(pass_registry.get(), "extension", string("producer"));
    assert(member(invoke(weaving, "rewind_on_extension_change", pass_registry.get()).get(),
                  "invalidated")->as.array.len == 2);

    constexpr auto extensions = "langsys.extcc.xext";
    const auto root = record(Field{"id", string("root")}, Field{"version", string("1")});
    const auto dependent = record(Field{"id", string("dep")}, Field{"version", string("2")},
        Field{"depends_on", strings({"root"})}, Field{"requires_versions", wrap("root", string("1"))},
        Field{"capabilities", strings({"type"})});
    const auto discovery = invoke(extensions, "discover_extensions",
        wrap("manifests", list(clone(dependent.get()), clone(root.get()))));
    assert(member(discovery.get(), "extensions")->as.array.len == 2);
    const auto initial = record(Field{"extensions", list(clone(root.get()))}, Field{"manifest", clone(dependent.get())});
    assert(truth(member(invoke(extensions, "validate_extension", initial.get()).get(), "valid")));
    auto loaded = invoke(extensions, "load_extension", initial.get());
    assert(text(element(member(invoke(extensions, "resolve_dependencies", loaded.get()).get(), "order"), 0))
           == "root");
    put(loaded.get(), "id", string("dep"));
    invoke(extensions, "activate_extension", loaded.get(), "invalid-input");
    put(loaded.get(), "id", string("root"));
    auto active = invoke(extensions, "activate_extension", loaded.get());
    put(active.get(), "id", string("dep"));
    active = invoke(extensions, "activate_extension", active.get());
    put(active.get(), "id", string("dep"));
    put(active.get(), "capability", string("type"));
    const auto capability = invoke(extensions, "query_extension_capability", active.get());
    assert(truth(member(capability.get(), "active")) && truth(member(capability.get(), "declared")));
    put(active.get(), "manifest", clone(dependent.get()));
    auto reloaded = invoke(extensions, "reload_extension", active.get());
    put(reloaded.get(), "id", string("root"));
    invoke(extensions, "deactivate_extension", reloaded.get(), "invalid-input");
    put(reloaded.get(), "id", string("dep"));
    auto deactivated = invoke(extensions, "deactivate_extension", reloaded.get());
    assert(!truth(member(element(member(deactivated.get(), "extensions"), 1), "active")));
}

Value production(std::string_view id, std::string_view lhs, std::initializer_list<std::string_view> rhs)
{
    auto result = record(Field{"id", string(id)}, Field{"rhs", strings(rhs)});
    if (!lhs.empty())
        put(result.get(), "lhs", string(lhs));
    return result;
}

void grammar()
{
    constexpr auto kernel = "langsys.extcc.xpg";
    const auto source = wrap("grammar", record(Field{"start", string("start")},
        Field{"nonterminals", strings({"start", "choice"})}, Field{"terminals", strings({"x"})},
        Field{"productions", list(production("begin", "start", {"choice", "x"}),
                                   production("empty", "choice", {}))},
        Field{"extension_points", wrap("choice.point", string("choice"))}));
    put(source.get(), "point", string("choice.point"));
    const auto point = invoke(kernel, "resolve_extension_point", source.get());
    assert(text(member(point.get(), "nonterminal")) == "choice");
    const auto prediction = invoke(kernel, "compute_first_follow", source.get());
    assert(text(element(member(prediction.get(), "nullable"), 0)) == "choice");
    assert(text(element(member(member(prediction.get(), "first"), "start"), 0)) == "x");
    assert(text(element(member(member(prediction.get(), "follow"), "choice"), 0)) == "x");
    assert(text(element(member(member(prediction.get(), "follow"), "start"), 0)) == "$");
    const auto parsed = invoke(kernel, "build_parse_table", source.get());
    assert(text(element(member(element(member(parsed.get(), "parse_table"), 0), "productions"), 0)) == "empty");

    put(source.get(), "production", production("also-x", "", {"x"}));
    const auto injection = invoke(kernel, "inject_production", source.get());
    const auto ambiguity = invoke(kernel, "detect_ambiguities", injection.get());
    const auto *conflict = element(member(ambiguity.get(), "ll1_conflicts"), 0);
    assert(text(member(conflict, "nonterminal")) == "choice");
    assert(text(element(member(conflict, "productions"), 1)) == "also-x");

    auto injected = production("at-point", "", {"another"});
    put(injected.get(), "point", string("choice.point"));
    const auto extension = record(Field{"terminals", strings({"y"})},
        Field{"nonterminals", strings({"another"})},
        Field{"productions", list(std::move(injected), production("new-rule", "another", {"y"}))});
    put(source.get(), "extensions", list(clone(extension.get())));
    const auto merged = invoke(kernel, "merge_grammars", source.get());
    const auto merged_prediction = invoke(kernel, "compute_first_follow", merged.get());
    assert(text(element(member(member(merged_prediction.get(), "first"), "choice"), 0)) == "y");
    assert(member(invoke(kernel, "detect_ambiguities", merged.get()).get(),
                  "ll1_conflicts")->as.array.len == 0);
    put(merged.get(), "tokens", strings({"y", "x"}));
    const auto combinator = invoke(kernel, "generate_combinator", merged.get());
    const auto *parsed_root = member(combinator.get(), "tree");
    const auto *parsed_choice = element(member(parsed_root, "children"), 0);
    assert(text(member(parsed_choice, "production")) == "at-point");
    put(merged.get(), "tree", clone(parsed_root));
    put(merged.get(), "rewrites", list(record(Field{"from", string("at-point")}, Field{"to", string("empty")},
                                             Field{"children", list()})));
    const auto rewritten = invoke(kernel, "rewrite_extension_parses", merged.get());
    const auto *choice = element(member(member(rewritten.get(), "tree"), "children"), 0);
    assert(text(member(choice, "production")) == "empty");
    assert(member(choice, "children")->as.array.len == 0);
    invoke(kernel, "generate_combinator", injection.get(), "invalid-input");
    put(source.get(), "production", production("bad", "start", {"x"}));
    invoke(kernel, "inject_production", source.get(), "invalid-input");
}

void syntax_tree()
{
    constexpr auto kernel = "langsys.extcc.xst";
    const auto leaf_type = record(Field{"kind", string("leaf")}, Field{"extension", string("literals")},
        Field{"children", list()}, Field{"attributes", wrap("text", string("string"))});
    const auto defined = invoke(kernel, "define_extension_node", record(
        Field{"schema", wrap("nodes", list(clone(leaf_type.get())))}, Field{"node",
        record(Field{"kind", string("root")}, Field{"children", strings({"leaf"})})}));
    auto production = record(Field{"id", string("parse")}, Field{"node", string("root")});
    const auto registered = invoke(kernel, "register_production", record(
        Field{"schema", clone(member(defined.get(), "schema"))}, Field{"production", std::move(production)}));
    const auto *schema = member(registered.get(), "schema");
    const auto literal = record(Field{"kind", string("leaf")}, Field{"children", list()},
        Field{"attributes", wrap("text", string("original"))});
    const auto composed = invoke(kernel, "compose_tree", record(Field{"schema", clone(schema)},
        Field{"production", string("parse")}, Field{"children", list(clone(literal.get()))}));
    const auto *tree = member(composed.get(), "tree");
    const auto query = record(Field{"schema", clone(schema)}, Field{"tree", clone(tree)},
                              Field{"extension", string("literals")});
    assert(truth(member(invoke(kernel, "validate_extension_schema", query.get()).get(), "valid")));
    const auto nodes = invoke(kernel, "query_extension_nodes", query.get());
    assert(number(element(member(element(member(nodes.get(), "nodes"), 0), "path"), 0)) == 0);
    const auto encoded = invoke(kernel, "serialize_tree", query.get());
    const auto *serialized = member(encoded.get(), "serialized");
    assert(member(serialized, "nodes")->as.array.len == 2);
    assert(!get(element(member(serialized, "nodes"), 0), "children"));
    const auto decoded = invoke(kernel, "deserialize_tree", record(
        Field{"schema", clone(schema)}, Field{"serialized", clone(serialized)}));
    const auto *child = element(member(member(decoded.get(), "tree"), "children"), 0);
    assert(text(member(member(child, "attributes"), "text")) == "original");
    put(get(literal.get(), "attributes"), "text", string("replacement"));
    const auto rewrite = record(Field{"schema", clone(schema)}, Field{"tree", clone(tree)},
        Field{"path", list(integer(0))}, Field{"replacement", clone(literal.get())});
    const auto rewritten = invoke(kernel, "rewrite_extension_subtree", rewrite.get());
    assert(text(member(member(element(member(member(rewritten.get(), "tree"), "children"), 0), "attributes"), "text"))
           == "replacement");
    assert(text(member(member(element(member(tree, "children"), 0), "attributes"), "text")) == "original");
    put(rewrite.get(), "replacement", clone(tree));
    invoke(kernel, "rewrite_extension_subtree", rewrite.get(), "invalid-input");
}

Value generic_type(std::string_view type, Value argument)
{
    return record(Field{"constructor", string(type)}, Field{"arguments", list(std::move(argument))});
}

void type_rules()
{
    constexpr auto kernel = "langsys.extcc.xtr";
    const auto var = wrap("var", string("T"));
    const auto registry = invoke(kernel, "register_type_rule", record(Field{"rules", list()}, Field{"rule",
        record(Field{"id", string("literal")}, Field{"parameters", strings({"T"})},
               Field{"type", generic_type("Literal", clone(var.get()))})}));
    put(registry.get(), "kind", string("literal"));
    put(registry.get(), "arguments", strings({"int"}));
    const auto resolved = invoke(kernel, "resolve_type", registry.get());
    assert(text(element(member(member(resolved.get(), "type"), "arguments"), 0)) == "int");

    const auto equality = record(Field{"left", generic_type("Box", clone(var.get()))},
        Field{"right", generic_type("Box", string("int"))});
    const auto unified = invoke(kernel, "unify_cross_extension", equality.get());
    assert(text(member(member(unified.get(), "bindings"), "T")) == "int");
    const auto recursive = record(Field{"left", clone(var.get())},
        Field{"right", generic_type("Box", clone(var.get()))});
    const auto occurs = invoke(kernel, "unify_cross_extension", recursive.get());
    assert(!truth(member(occurs.get(), "compatible")));
    const auto constraints = wrap("constraints", list(clone(equality.get()),
        record(Field{"left", clone(var.get())}, Field{"right", string("float")})));
    const auto check = invoke(kernel, "check_extension_types", constraints.get());
    assert(!truth(member(check.get(), "compatible")));
    const auto inference = invoke(kernel, "infer_extension_vars", constraints.get());
    assert(text(member(member(inference.get(), "bindings"), "T")) == "int");
    const auto diagnostic = invoke(kernel, "emit_type_diagnostics", constraints.get());
    assert(number(member(element(member(diagnostic.get(), "diagnostics"), 0), "constraint")) == 1);
    const auto closure = invoke(kernel, "compute_subtype_rel", wrap("types", list(
        record(Field{"id", string("Leaf")}, Field{"supertypes", strings({"Branch"})}),
        record(Field{"id", string("Branch")}, Field{"supertypes", strings({"Root"})}),
        wrap("id", string("Root")))));
    assert(text(element(member(member(closure.get(), "strict_supertypes"), "Leaf"), 1)) == "Root");
}

void semantic_rules()
{
    constexpr auto kernel = "langsys.extcc.xsem";
    const auto rule = record(Field{"kind", string("use")}, Field{"extension", string("demo")},
        Field{"required_attributes", wrap("type", string("string"))},
        Field{"inherited_attributes", strings({"type"})}, Field{"effects", strings({"read"})});
    const auto registered = invoke(kernel, "register_semantic_rule",
        record(Field{"rules", list()}, Field{"rule", clone(rule.get())}));
    const auto root = record(Field{"kind", string("root")}, Field{"defines", strings({"defined"})},
        Field{"attributes", wrap("type", string("int"))}, Field{"children", list(
        record(Field{"kind", string("use")}, Field{"extension", string("demo")},
               Field{"uses", strings({"defined", "missing"})}))});
    const auto input = record(Field{"rules", clone(member(registered.get(), "rules"))},
                              Field{"tree", clone(root.get())});
    const auto incomplete = invoke(kernel, "dispatch_extension_check", input.get());
    assert(!truth(member(incomplete.get(), "valid")));
    const auto decorated = invoke(kernel, "propagate_attributes", input.get());
    put(input.get(), "tree", clone(member(decorated.get(), "tree")));
    const auto child = element(member(member(decorated.get(), "tree"), "children"), 0);
    assert(text(member(member(child, "attributes"), "type")) == "int");
    const auto checks = invoke(kernel, "dispatch_extension_check", input.get());
    assert(truth(member(checks.get(), "valid")));
    const auto symbols = invoke(kernel, "build_symbol_table", input.get());
    assert(text(member(element(member(symbols.get(), "symbols"), 0), "name")) == "defined");
    const auto uses = invoke(kernel, "check_def_before_use", input.get());
    assert(text(member(element(member(uses.get(), "diagnostics"), 0), "detail")) == "missing");
    const auto diagnostics = invoke(kernel, "emit_semantic_diagnostics", input.get());
    assert(member(diagnostics.get(), "diagnostics")->as.array.len == 1);
    const auto effects = invoke(kernel, "analyze_side_effects", input.get());
    assert(text(element(member(effects.get(), "effects"), 0)) == "read");
    assert(truth(member(effects.get(), "unknown")));
    const auto blocks = list(record(Field{"name", string("entry")}, Field{"successors", strings({"done"})}),
        wrap("name", string("done")), wrap("name", string("dead")));
    const auto reach = invoke(kernel, "check_reachability", wrap("module", wrap("functions",
        list(record(Field{"name", string("f")}, Field{"blocks", clone(blocks.get())})))));
    assert(number(member(reach.get(), "dead_blocks")) == 1);
}

Value c_target(Value input)
{
    put(input.get(), "target_spec", wrap("name", string("c")));
    return input;
}

void extension_codegen()
{
    constexpr auto kernel = "langsys.extcc.xcg";
    const auto rule = record(Field{"extension", string("examples")}, Field{"kind", string("display")},
        Field{"arity", integer(2)}, Field{"template", string("emit(${0}, ${1});")},
        Field{"requires", strings({"display"})});
    const auto registered = invoke(kernel, "register_emission_rule",
        c_target(record(Field{"rules", list()}, Field{"rule", clone(rule.get())})));
    const auto node = record(Field{"extension", string("examples")}, Field{"kind", string("display")},
        Field{"operands", list(record(Field{"kind", string("identifier")}, Field{"value", string("item")}),
                               record(Field{"kind", string("string")}, Field{"value", string("a\"b\n")}))});
    const auto input = c_target(record(Field{"rules", clone(member(registered.get(), "rules"))},
                                       Field{"node", clone(node.get())}, Field{"nodes", list(clone(node.get()))}));
    const auto constraint = invoke(kernel, "validate_target_constraints", input.get());
    assert(!truth(member(constraint.get(), "valid")));
    invoke(kernel, "dispatch_extension_emit", input.get(), "invalid-input");
    put(get(input.get(), "target_spec"), "features", strings({"display"}));
    const auto emitted = invoke(kernel, "dispatch_extension_emit", input.get());
    assert(text(member(emitted.get(), "source")) == "emit(item, \"a\\042b\\012\");\n");
    const auto translated = invoke(kernel, "lower_to_target", input.get());
    assert(text(member(translated.get(), "source")) == text(member(emitted.get(), "source")));
    const auto preamble = invoke(kernel, "emit_header_preamble", c_target(record(Field{"guard", string("TEST_H")},
        Field{"headers", list(wrap("path", string("stdint.h")))})));
    assert(text(member(preamble.get(), "source")) == "#ifndef TEST_H\n#define TEST_H\n#include <stdint.h>\n");
    assert(text(member(preamble.get(), "suffix")) == "#endif\n");
    const auto units = c_target(record(Field{"required", strings({"entry"})}, Field{"units", list(
        record(Field{"id", string("entry")}, Field{"depends_on", strings({"common"})},
               Field{"source", string("int entry(void) {return common();}")}),
        record(Field{"id", string("unrelated")}, Field{"source", string("int unrelated;")}),
        record(Field{"id", string("common")}, Field{"source", string("int common(void) {return 1;}")}))}));
    const auto order = invoke(kernel, "compose_emission_order", units.get());
    assert(text(element(member(order.get(), "order"), 2)) == "entry");
    const auto runtime = invoke(kernel, "emit_extension_runtime", units.get());
    assert(text(element(member(runtime.get(), "units"), 0)) == "common");
    assert(text(member(runtime.get(), "source")).find("unrelated") == std::string_view::npos);
    const auto add = record(Field{"op", string("add")}, Field{"result", string("n")},
                            Field{"operands", list(integer(20), integer(22))});
    const auto block = record(Field{"name", string("entry")}, Field{"instructions", list(clone(add.get()))},
                              Field{"successors", list()});
    const auto functions = list(record(Field{"name", string("f")}, Field{"entry", string("entry")},
                                       Field{"blocks", list(clone(block.get()))}));
    const auto optimized = invoke(kernel, "optimize_extension_code", c_target(record(
        Field{"module", wrap("functions", clone(functions.get()))}, Field{"passes", strings({"fold_constants"})})));
    const auto *function = element(member(member(optimized.get(), "module"), "functions"), 0);
    const auto *body = member(element(member(function, "blocks"), 0), "instructions");
    assert(number(member(element(body, 0), "value")) == 42);
}

} // namespace

int main()
{
    concurrency();
    ffi();
    extcc();
    grammar();
    syntax_tree();
    type_rules();
    semantic_rules();
    extension_codegen();
}
