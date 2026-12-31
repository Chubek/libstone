#ifndef MLVM_MEMORY_INSTRUMENTATION_HPP
#define MLVM_MEMORY_INSTRUMENTATION_HPP

#include "catalog_operations.hpp"
#include "../backend/native.h"

namespace mlvm::ilkern::detail::memory_catalog {

inline Value runtime_call(std::string_view target, Value arguments)
{
    auto payload = object(), options = object();
    put(payload.get(), "target", string(target));
    put(payload.get(), "args", std::move(arguments));
    put(options.get(), "operation", string("lower_call"));
    auto envelope = owned(mlvm_bekern_run("bekern.codegen.calling_convention", payload.get(), options.get()));
    const auto *result = get(envelope.get(), "result");
    const auto body = items(get(get(result, "value"), "instructions"));
    if (text(get(result, "status")) != "ok" || body.size() != 1)
        throw std::invalid_argument("runtime hook call could not be lowered");
    return clone(body.front());
}

inline bool machine_flag(Json record, std::string_view key)
{
    const auto *value = get(record, key);
    if (value && value->kind != MLVM_K_BOOL)
        throw std::invalid_argument(std::string(key) + " must be a bool");
    return value && value->as.boolean;
}

// Hooks are lowered before register allocation and ABI assignment. Memory
// annotations describe virtual register addresses, not text to be re-parsed.
// The supplied hook implementation owns shadow-memory and collector policy.
inline Value instrument(std::string_view kernel, std::string_view operation, Json payload)
{
    const bool sanitizer = kernel == "langsys.memory.sanitizer";
    const auto *machine = langsys_cfg::argument(payload, "machine_ir");
    if (!machine)
        machine = data(payload);
    const auto *input = langsys_cfg::require_array(get(machine, "instructions"), "machine instructions");
    if (text(get(machine, "phase")) != "pre_abi" || !machine_flag(machine, "memory_annotations_complete"))
        throw std::invalid_argument("requires pre_abi machine IR with complete memory annotations");
    const auto *policy = langsys_cfg::argument(payload, sanitizer ? "sanitizer_policy" : "gc_policy");
    if (policy && policy->kind != MLVM_K_OBJECT)
        throw std::invalid_argument("instrumentation policy must be an object");
    const auto *hooks = get(policy, "hooks");
    const bool describe = operation == "identify_pointer_stores";
    const bool combine = operation == "emit_runtime_hooks";
    const auto enabled = [&](std::string_view key, std::string_view op) {
        return operation == op || (combine && get(hooks, key));
    };
    const auto hook = [&](std::string_view key) {
        return langsys_cfg::required_name(get(hooks, key), std::string(key) + " runtime hook");
    };
    const auto bounds = enabled("bounds", "instrument_bounds") ? hook("bounds") : std::string_view{};
    const auto lifetime_hook = enabled("lifetime", "instrument_lifetime") ? hook("lifetime") : std::string_view{};
    const auto race = enabled("race", "instrument_race") ? hook("race") : std::string_view{};
    const auto write = enabled("write", "insert_write_barrier") ? hook("write") : std::string_view{};
    const auto read = enabled("read", "insert_read_barrier") ? hook("read") : std::string_view{};
    const auto safepoint = enabled("safepoint", "insert_safepoint") ? hook("safepoint") : std::string_view{};
    if (combine && bounds.empty() && lifetime_hook.empty() && race.empty())
        throw std::invalid_argument("requires at least one sanitizer runtime hook");
    if (!read.empty() && text(get(policy, "read_mode")) != "observe")
        throw std::invalid_argument("read barriers require a non-replacing observe-mode hook");
    if (!write.empty() && text(get(policy, "write_mode")) != "post")
        throw std::invalid_argument("write barriers require a post-store hook");

    auto body = array(), stores = array();
    long long inserted = 0;
    size_t index = 0;
    for (const auto *instruction : items(input)) {
        const auto opcode = langsys_cfg::required_name(get(instruction, "opcode"), "machine opcode");
        const auto *memory = get(instruction, "memory");
        if (!memory && (opcode.starts_with("load") || opcode.starts_with("store")))
            throw std::invalid_argument("memory instruction is missing its memory annotation");
        const auto kind = memory ? langsys_cfg::required_name(get(memory, "kind"), "memory operation") : "";
        const bool reading = kind == "load", writing = kind == "store";
        const bool alloc = kind == "allocate", free = kind == "free";
        if (memory && !reading && !writing && !alloc && !free)
            throw std::invalid_argument("unsupported machine memory annotation kind");
        const bool pointer = machine_flag(memory, "pointer");
        const bool atomic = machine_flag(memory, "atomic");
        const auto address = memory ? langsys_cfg::required_name(get(memory, "address"), "virtual address")
                                    : std::string_view{};
        const auto width = memory && !free ? size_value(get(memory, "width"), "memory access width") : 0;
        if (memory && !free && width == 0)
            throw std::invalid_argument("memory access width must be positive");
        const auto emit = [&](std::string_view name, Value arguments) {
            push(body.get(), runtime_call(name, std::move(arguments)));
            ++inserted;
        };
        const auto memory_args = [&] {
            auto args = array();
            push(args.get(), string(address));
            push(args.get(), byte_count(width));
            // Hook ABI: load = 0, store = 1, allocate = 2, free = 3.
            push(args.get(), integer(reading ? 0 : writing ? 1 : alloc ? 2 : 3));
            return args;
        };
        if (pointer && writing) {
            auto store = object();
            put(store.get(), "index", byte_count(index));
            put(store.get(), "address", string(address));
            put(store.get(), "value", string(langsys_cfg::required_name(get(memory, "value"), "stored pointer")));
            push(stores.get(), std::move(store));
        }
        ++index;
        if (describe)
            continue;
        if (!bounds.empty() && (reading || writing))
            emit(bounds, memory_args());
        if (!lifetime_hook.empty() && (reading || writing || free))
            emit(lifetime_hook, memory_args());
        if (!race.empty() && (reading || writing) && !atomic)
            emit(race, memory_args());
        if (!safepoint.empty())
            if (const auto *roots = get(instruction, "safepoint_roots")) {
                auto args = array();
                for (const auto *root : items(langsys_cfg::require_array(roots, "safepoint roots")))
                    push(args.get(), string(langsys_cfg::required_name(root, "safepoint root")));
                emit(safepoint, std::move(args));
            }
        push(body.get(), clone(instruction));
        if (!lifetime_hook.empty() && alloc)
            emit(lifetime_hook, memory_args());
        if (pointer && ((writing && !write.empty()) || (reading && !read.empty()))) {
            auto args = array();
            push(args.get(), string(address));
            push(args.get(), string(langsys_cfg::required_name(get(memory, "value"), "accessed pointer")));
            emit(writing ? write : read, std::move(args));
        }
    }

    auto result = object();
    if (!sanitizer)
        put(result.get(), "pointer_stores", std::move(stores));
    if (!describe) {
        auto output = clone(machine);
        put(output.get(), "instructions", std::move(body));
        put(result.get(), "machine_ir", std::move(output));
        put(result.get(), "inserted_hooks", integer(inserted));
    }
    return result;
}

} // namespace mlvm::ilkern::detail::memory_catalog

#endif
