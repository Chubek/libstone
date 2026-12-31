#include "compiler.h"
#include "compiler_detail.hpp"
#include "../backend/native.h"
#include "../ffi/catalog_services.hpp"

#include <algorithm>
#include <array>

namespace mlvm::ilkern::detail {
#ifdef MLVM_HAVE_ISL
Value polyhedral(std::string_view, std::string_view, const mlvm_k_value *, const mlvm_k_value *);
#endif

namespace {

struct Invocation {
    const mlvm_catalog_entry &entry;
    const mlvm_k_value *metadata;
    unsigned depth;
    std::string error;
    Value pipeline_diagnostics;
    bool unavailable = false;
};

constexpr unsigned max_depth = 64;

const mlvm_catalog_entry *find(std::string_view name)
{
    if (name.starts_with("domainlet."))
        name.remove_prefix(sizeof("domainlet.") - 1);
    return mlvm_catalog_find(std::string(name).c_str());
}

Value run(const mlvm_catalog_entry &, const mlvm_k_value *, const mlvm_k_value *, unsigned);

bool has_compiler_langsys_executor(std::string_view name, std::string_view source)
{
    if (name.starts_with("langsys.optimization."))
        return true;
    if (source != "default")
        return false;
    constexpr std::string_view families[] = {
        "langsys.analyzer.", "langsys.generator.", "langsys.interop.", "langsys.intrinsics.",
        "langsys.ir.", "langsys.memory.", "langsys.polyhedral.", "langsys.transformer.",
        "langsys.validator."
    };
    return has_catalog_services(name) || std::ranges::any_of(families, [name](std::string_view prefix) {
        return name.starts_with(prefix);
    });
}

std::string failure_message(const mlvm_k_value *result)
{
    const auto diagnostics = items(get(result, "diagnostics"));
    if (!diagnostics.empty())
        return std::string(text(get(diagnostics.front(), "message"), "kernel failed"));
    return "kernel failed";
}

void check_result(const mlvm_k_value *result, std::string_view name)
{
    if (text(get(result, "status")) == "ok")
        return;
    const auto message = std::string(name) + ": " + failure_message(result);
    const auto diagnostics = items(get(result, "diagnostics"));
    if (!diagnostics.empty() && text(get(diagnostics.front(), "code")) == "unimplemented-operation")
        throw Unavailable(message);
    throw std::invalid_argument(message);
}

Value forward(const Invocation &call, std::string_view operation,
              const mlvm_k_value *payload, const mlvm_k_value *options)
{
    const auto *route = get(get(call.metadata, "routes"), operation);
    const auto name = text(get(route, "kernel"));
    const auto target_operation = text(get(route, "operation"));
    const auto *target = find(name);
    if (!target)
        throw Unavailable("routed kernel is unavailable: " + std::string(name));
    auto forwarded = clone(options);
    put(forwarded.get(), "operation", string(target_operation));
    auto envelope = run(*target, payload, forwarded.get(), call.depth + 1);
    const auto *result = get(envelope.get(), "result");
    check_result(result, name);

    auto value = object();
    put(value.get(), "routed_kernel", string(name));
    put(value.get(), "routed_operation", string(target_operation));
    put(value.get(), "status", clone(get(result, "status")));
    put(value.get(), "value", clone(get(result, "value")));
    put(value.get(), "diagnostics", clone(get(result, "diagnostics")));
    return value;
}

Value pipeline(std::string_view operation, const mlvm_k_value *source, Invocation &call)
{
    const auto stages = items(get(source, "stages"));
    auto trace = array();
    if (operation == "list_stages" || operation == "describe_pipeline") {
        for (const auto *stage : stages) {
            if (operation == "list_stages") {
                push(trace.get(), clone(stage->kind == MLVM_K_OBJECT ? get(stage, "module") : stage));
            } else if (stage->kind == MLVM_K_OBJECT) {
                push(trace.get(), clone(stage));
            } else {
                auto descriptor = object();
                put(descriptor.get(), "module", clone(stage));
                push(trace.get(), std::move(descriptor));
            }
        }
        auto value = object();
        put(value.get(), "stages", std::move(trace));
        if (operation == "describe_pipeline") {
            put(value.get(), "backend_advertisement",
                owned(mlvm_catalog_advertisement(mlvm_bekern_codegen_calling_convention_entry())));
            put(value.get(), "cfg_class", clone(nullptr));
            put(value.get(), "fekern_visitor_available", boolean(false));
        }
        return value;
    }

    auto current = clone(data(source));
    for (const auto *stage : stages) {
        const auto name = text(stage->kind == MLVM_K_OBJECT ? get(stage, "module") : stage);
        auto step = object();
        put(step.get(), "module", string(name));
        try {
            const auto *entry = find(name);
            if (!entry)
                throw std::invalid_argument("unknown pipeline stage: " + std::string(name));
            const auto *overrides = get(stage, "options");
            auto options = overrides && overrides->kind == MLVM_K_OBJECT ? clone(overrides) : object();
            if (const auto *requested = get(stage, "operation"))
                put(options.get(), "operation", clone(requested));
            const auto *requested = get(options.get(), "operation");
            if (requested && requested->kind != MLVM_K_STRING && requested->kind != MLVM_K_NULL)
                throw std::invalid_argument("pipeline stage operation must be a string or null");

            const auto *stage_input = get(stage, "data");
            if (!stage_input)
                stage_input = current.get();
            Value payload;
            if (std::string_view(entry->name).starts_with("bekern.") && stage_input->kind == MLVM_K_OBJECT) {
                payload = clone(stage_input);
            } else {
                payload = object();
                put(payload.get(), "data", clone(stage_input));
            }
            auto envelope = run(*entry, payload.get(), options.get(), call.depth + 1);
            const auto *result = get(envelope.get(), "result");
            put(step.get(), "operation", clone(get(result, "operation")));
            put(step.get(), "status", clone(get(result, "status")));
            if (text(get(result, "status")) == "ok") {
                current = clone(get(result, "value"));
            } else {
                call.pipeline_diagnostics = clone(get(result, "diagnostics"));
                put(step.get(), "value", clone(get(result, "value")));
            }
        } catch (const std::invalid_argument &error) {
            auto diagnostic = object();
            put(diagnostic.get(), "severity", string("error"));
            put(diagnostic.get(), "code", string("invalid-input"));
            put(diagnostic.get(), "message", string(error.what()));
            call.pipeline_diagnostics = array();
            push(call.pipeline_diagnostics.get(), std::move(diagnostic));
            put(step.get(), "operation", clone(get(stage, "operation")));
            put(step.get(), "status", string("error"));
        }
        if (call.pipeline_diagnostics)
            put(step.get(), "diagnostics", clone(call.pipeline_diagnostics.get()));
        push(trace.get(), std::move(step));
        if (call.pipeline_diagnostics)
            break;
    }
    auto value = object();
    put(value.get(), "data", std::move(current));
    put(value.get(), "stages", std::move(trace));
    put(value.get(), "composed", boolean(!call.pipeline_diagnostics));
    return value;
}

mlvm_k_value *execute(const char *operation, const mlvm_k_value *payload,
                      const mlvm_k_value *options, void *context, const char **error) noexcept
{
    auto &call = *static_cast<Invocation *>(context);
    try {
        try {
            const std::string_view name = call.entry.name;
            const std::string_view executor_source = call.entry.executor_source;
#ifdef MLVM_HAVE_ISL
            if (name.starts_with("langsys.polyhedral."))
                if (auto value = polyhedral(name, operation, payload, options))
                    return value.release();
#endif
            if (name == "ilkern.compose.pipeline")
                return pipeline(operation, data(payload), call).release();
            if (name == "ilkern.backend.isel_suite" && std::string_view(operation) == "select_universal") {
                const auto *source = data(payload);
                auto input = source && source->kind == MLVM_K_OBJECT ? clone(source) : object();
                auto selection_options = clone(options);
                put(input.get(), "universal", boolean(true));
                put(selection_options.get(), "operation", string("cover_dag"));
                constexpr auto backend = "bekern.isel.instruction_selection";
                auto selection = owned(mlvm_bekern_run(backend, input.get(), selection_options.get()));
                const auto *result = get(selection.get(), "result");
                check_result(result, backend);
                auto value = object();
                put(value.get(), "machine_ir", clone(get(result, "value")));
                return value.release();
            }
            if (executor_source == "forward")
                return forward(call, operation, payload, options).release();
            if (executor_source == "default" && has_catalog_services(name)) {
                if (name == "langsys.extcc.xphase" && std::string_view(operation) == "apply_extension_phases") {
                    const auto stages = extension_phase_pipeline(data(payload));
                    return pipeline("run_pipeline", stages.get(), call).release();
                }
                if (auto value = catalog_services(name, operation, payload))
                    return value.release();
            }
            constexpr std::array<Executor, 9> executors{
                core, analysis, optimization, lowering, compute, dialects, frontend, metaprogramming,
                backend_bridge
            };
            for (auto executor : executors)
                if (auto value = executor(name, operation, payload, options))
                    return value.release();
            if (has_compiler_langsys_executor(name, executor_source))
                return mlvm_catalog_execute_langsys(operation, payload, options,
                                                   const_cast<mlvm_catalog_entry *>(&call.entry), error);
            throw Unavailable(std::string(name) + "." + operation + " has no native implementation");
        } catch (const Unavailable &exception) {
            call.unavailable = true;
            call.error = exception.what();
        } catch (const std::logic_error &exception) {
            call.error = exception.what();
        } catch (const std::runtime_error &exception) {
            call.error = exception.what();
        }
        *error = call.error.c_str();
    } catch (...) {
        return nullptr;
    }
    return nullptr;
}

Value run(const mlvm_catalog_entry &entry, const mlvm_k_value *payload,
          const mlvm_k_value *options, unsigned depth)
{
    if (depth >= max_depth)
        throw std::invalid_argument("pipeline nesting limit exceeded");
    const std::string_view name = entry.name;
    if (name.starts_with("bekern."))
        return owned(mlvm_bekern_run(entry.name, payload, options));
    const std::string_view executor = entry.executor_source;
    const bool needs_executor = name.starts_with("ilkern.") || has_compiler_langsys_executor(name, executor) ||
                                executor == "custom" || executor == "isl";
    mlvm_kernel kernel{};
    mlvm_k_value *metadata = nullptr;
    Invocation call{entry, nullptr, depth, {}, {}};
    if (!mlvm_catalog_kernel(&entry, needs_executor ? execute : nullptr, &call, &kernel, &metadata))
        throw std::bad_alloc();
    Value owned_metadata(metadata);
    call.metadata = metadata;
    auto envelope = owned(mlvm_kernel_run(&kernel, payload, options));
    if (call.pipeline_diagnostics) {
        auto *result = get(envelope.get(), "result");
        put(result, "status", string("error"));
        put(result, "diagnostics", std::move(call.pipeline_diagnostics));
    }
    if (call.unavailable) {
        auto *diagnostics = get(get(envelope.get(), "result"), "diagnostics");
        put(diagnostics->as.array.items[0], "code", string("unimplemented-operation"));
    }
    return envelope;
}

} // namespace
} // namespace mlvm::ilkern::detail

extern "C" mlvm_k_value *mlvm_ilkern_run(const char *name, const mlvm_k_value *payload,
                                         const mlvm_k_value *options)
{
    using namespace mlvm::ilkern::detail;
    if (!name || (payload && payload->kind != MLVM_K_OBJECT) ||
        (options && options->kind != MLVM_K_OBJECT))
        return nullptr;
    try {
        const auto *entry = find(name);
        if (!entry)
            return nullptr;
        return run(*entry, payload, options, 0).release();
    } catch (...) {
        return nullptr;
    }
}
