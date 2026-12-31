#include "native.h"
#include "../ir/compiler_detail.hpp"

#include <algorithm>

namespace mlvm::ilkern::detail {
namespace {

constexpr auto assembler = "bekern.codegen.assembler_emission";
constexpr auto binary = "bekern.codegen.binary_encoding";
constexpr auto frames = "bekern.codegen.frame_lowering";
constexpr auto calls = "bekern.codegen.calling_convention";
constexpr auto isel = "bekern.isel.instruction_selection";
constexpr auto legalizer = "bekern.isel.legalization";
constexpr auto linear_scan = "bekern.regalloc.linear_scan";
constexpr auto graph_coloring = "bekern.regalloc.graph_coloring";

Value advertisement(const char *kernel)
{
    return owned(mlvm_catalog_advertisement(mlvm_catalog_find(kernel)));
}

Value record(const mlvm_k_value *source)
{
    if (!source || source->kind == MLVM_K_NULL)
        return object();
    if (source->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("backend input must be an object");
    return clone(source);
}

Value invoke(const char *kernel, std::string_view op, const mlvm_k_value *source,
             const mlvm_k_value *options = nullptr)
{
    auto flags = record(options);
    put(flags.get(), "operation", string(op));
    const auto reply = owned(mlvm_bekern_run(kernel, source, flags.get()));
    const auto *result = get(reply.get(), "result");
    if (text(get(result, "status")) == "ok")
        return clone(get(result, "value"));

    const auto diagnostics = items(get(result, "diagnostics"));
    const auto *diagnostic = diagnostics.empty() ? nullptr : diagnostics.front();
    const auto message = std::string(kernel) + ": " +
        std::string(text(get(diagnostic, "message"), "backend operation failed"));
    if (text(get(diagnostic, "code")) == "unimplemented-operation")
        throw Unavailable(message);
    throw std::invalid_argument(message);
}

Value codegen(std::string_view op, const mlvm_k_value *source)
{
    auto result = object();
    if (op == "describe_encoding") {
        put(result.get(), "data", record(source));
        put(result.get(), "assembler", advertisement(assembler));
        put(result.get(), "binary", advertisement(binary));
        return result;
    }

    const mlvm_k_value *instructions = nullptr;
    for (const auto *key : {"instructions", "ops", "machine_ir", "ir"}) {
        const auto *member = get(source, key);
        if (!member)
            continue;
        if (instructions)
            throw std::invalid_argument("supply one machine instruction sequence");
        instructions = member;
    }
    if (instructions && instructions->kind == MLVM_K_OBJECT) {
        instructions = get(instructions, "instructions");
        if (!instructions)
            throw std::invalid_argument("machine IR record requires an instructions array");
    }
    const auto *assembly = get(source, "assembly");
    const auto *words = get(source, "values");
    if (words && get(source, "words"))
        throw std::invalid_argument("supply one raw word array");
    if (!words)
        words = get(source, "words");
    if (unsigned(instructions != nullptr) + unsigned(assembly != nullptr) + unsigned(words != nullptr) != 1)
        throw std::invalid_argument("supply exactly one of machine instructions, assembly, or raw words");

    if (words && op == "encode_binary") {
        if (words->kind != MLVM_K_ARRAY || words->as.array.len == 0)
            throw std::invalid_argument("encode_binary requires a nonempty raw word array");
        put(result.get(), "binary", invoke(binary, "encode_instruction", source));
        return result;
    }
    if (words)
        throw std::invalid_argument("raw words can only be used with encode_binary");

    Value printed;
    if (instructions) {
        if (instructions->kind != MLVM_K_ARRAY || instructions->as.array.len == 0)
            throw std::invalid_argument("machine instructions must be a nonempty array");
        auto machine = object();
        put(machine.get(), "instructions", clone(instructions));
        printed = invoke(assembler, "print_asm", machine.get());
        assembly = get(printed.get(), "assembly");
    }
    if (text(assembly).find_first_not_of(" \t\r\n") == std::string_view::npos)
        throw std::invalid_argument("expected nonempty assembly");
    if (op == "emit_assembly") {
        put(result.get(), "assembly", clone(assembly));
        return result;
    }
    auto artifact_source = object();
    put(artifact_source.get(), "assembly", clone(assembly));
    put(artifact_source.get(), "target", clone(get(source, "target")));
    const bool is_object = op == "emit_object";
    put(artifact_source.get(), "format", string(is_object ? "elf" : "bin"));
    auto artifact = invoke(binary, "build_binary", artifact_source.get());
    put(result.get(), is_object ? "object" : "binary", std::move(artifact));
    if (is_object)
        put(result.get(), "emitted", boolean(true));
    return result;
}

struct Route {
    std::string_view operation;
    const char *target;
    std::string_view backend_operation;
    std::string_view output;
};

constexpr Route routes[] = {
    {"lower_frame", frames, "lower_frame", "machine_ir"},
    {"assign_stack_slots", frames, "assign_stack_slots", "machine_ir"},
    {"compute_frame_size", frames, "compute_frame_size", "frame"},
    {"assign_args", calls, "assign_args", "lowered_call"},
    {"lower_call", calls, "lower_call", "lowered_call"},
    {"lower_return", calls, "lower_return", "lowered_return"},
    {"match_patterns", isel, "match_patterns", "patterns"},
    {"select_instructions", isel, "select_instructions", "machine_ir"},
    {"legalize", legalizer, "legalize_ir", "machine_ir"},
    {"compute_live_intervals", linear_scan, "compute_live_intervals", "live_intervals"},
    {"linear_scan", linear_scan, "scan_allocate", "allocation"},
    {"graph_color", graph_coloring, "color_graph", "allocation"},
};

Value lower(std::string_view op, const mlvm_k_value *source, const mlvm_k_value *options)
{
    auto input = record(source);
    auto result = object();
    const auto route = std::ranges::find(routes, op, &Route::operation);
    if (route != std::end(routes)) {
        put(result.get(), route->output, invoke(route->target, route->backend_operation, input.get(), options));
        if (op == "assign_args")
            put(result.get(), "abi", advertisement(calls));
        return result;
    }
    if (op == "describe_frame") {
        put(result.get(), "backend", advertisement(frames));
    } else if (op == "describe_abi") {
        put(result.get(), "abi", advertisement(calls));
    } else if (op == "describe_target") {
        put(result.get(), "target", std::move(input));
        put(result.get(), "isel", advertisement(isel));
        return result;
    } else if (op == "describe_registers") {
        put(result.get(), "linear_scan", advertisement(linear_scan));
        put(result.get(), "graph_coloring", advertisement(graph_coloring));
    } else {
        return {};
    }
    put(result.get(), "data", std::move(input));
    return result;
}

Value architecture(std::string_view op, const mlvm_k_value *source, const mlvm_k_value *options)
{
    constexpr std::string_view prefix = "bekern.arch.";
    const auto family = text(get(source, "family"), text(get(source, "arch"), text(get(source, "target"))));
    auto kernel = text(get(source, "kernel"), text(get(source, "module")));
    if (kernel.starts_with("domainlet."))
        kernel.remove_prefix(sizeof("domainlet.") - 1);
    if (kernel.starts_with(prefix))
        kernel.remove_prefix(prefix.size());

    auto targets = array();
    const bool plan = op == "plan_target_pipeline";
    if (plan && family.empty() && kernel.empty())
        throw std::invalid_argument("target planning requires an architecture family or kernel");
    constexpr std::string_view phases[] = {"abi", "compute", "simd", "encoding", "binformat", "btf"};
    std::vector<std::pair<size_t, Value>> ordered;
    const auto backend_op = text(get(source, "operation"), text(get(options, "backend_operation")));
    const mlvm_catalog_entry *routed = nullptr;
    for (const auto& entry : mlvm_catalog) {
        const std::string_view name = entry.name;
        if (!name.starts_with(prefix))
            continue;
        const auto module = name.substr(prefix.size());
        if ((!family.empty() && module != family &&
             !(module.starts_with(family) && module.substr(family.size()).starts_with('_'))) ||
            (!kernel.empty() && module != kernel))
            continue;
        auto descriptor = object();
        put(descriptor.get(), "module", string(module));
        put(descriptor.get(), "name", string(name));
        put(descriptor.get(), "advertisement", advertisement(entry.name));
        if (op == "route_arch_operation" &&
            (backend_op.empty() || mlvm_catalog_advertises(&entry, std::string(backend_op).c_str()))) {
            if (routed)
                throw std::invalid_argument("architecture route is ambiguous; supply an explicit kernel");
            routed = &entry;
        }
        if (plan) {
            const auto separator = module.rfind('_');
            const auto suffix = separator == module.npos ? module : module.substr(separator + 1);
            const auto phase = std::ranges::find(phases, suffix);
            if (phase != std::end(phases)) {
                auto stage = object();
                put(stage.get(), "stage", string(*phase));
                put(stage.get(), "kernel", string(name));
                ordered.emplace_back(static_cast<size_t>(phase - std::begin(phases)), std::move(stage));
            }
        }
        push(targets.get(), std::move(descriptor));
    }
    if (targets->as.array.len == 0)
        throw Unavailable("no built-in backend architecture matches the requested selector");
    auto result = object();
    if (op == "route_arch_operation") {
        if (!routed)
            throw Unavailable("no selected architecture kernel supports the requested operation");
        auto input = record(get(source, "payload"));
        put(result.get(), "target", advertisement(routed->name));
        put(result.get(), "backend_result", invoke(routed->name,
            backend_op.empty() ? routed->operations[0] : backend_op, input.get(), options));
        return result;
    }
    if (plan) {
        if (ordered.empty())
            throw Unavailable("matching architecture kernels have no native plan stages");
        std::ranges::stable_sort(ordered, {}, [](const auto& stage) { return stage.first; });
        auto stages = array();
        for (auto& [phase, stage] : ordered)
            push(stages.get(), std::move(stage));
        put(result.get(), "stage_count", integer(stages->as.array.len));
        put(result.get(), "pipeline", std::move(stages));
    }
    put(result.get(), "count", integer(targets->as.array.len));
    put(result.get(), "targets", std::move(targets));
    return result;
}

} // namespace

Value backend_bridge(std::string_view kernel, std::string_view op,
                     const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (kernel == "ilkern.lowering.codegen_bridge")
        return codegen(op, data(payload));
    if (kernel == "ilkern.backend.arch_bridge")
        return architecture(op, data(payload), options);
    if (kernel == "ilkern.lowering.backend_bridge" || kernel == "ilkern.lowering.call_abi_builder" ||
        kernel == "ilkern.lowering.isel_bridge" || kernel == "ilkern.lowering.regalloc_bridge")
        return lower(op, data(payload), options);
    return {};
}

} // namespace mlvm::ilkern::detail
