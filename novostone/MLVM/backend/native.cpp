#include "native.h"
#include "detail.hpp"

#include <cstring>

namespace mlvm::bekern::detail {

Value execute(const mlvm_catalog_entry &entry, std::string_view operation,
              const mlvm_k_value *payload, const mlvm_k_value *options)
{
    const std::string_view category = entry.category;
    if (category == "arch") {
        if (auto result = binary_formats(entry.name, operation, payload, options))
            return result;
        return architecture(entry.name, operation, payload, options);
    }

    static constexpr struct {
        std::string_view category;
        Executor *executor;
    } families[] = {
        {"codegen", codegen},
        {"isel", isel},
        {"layout", layout},
        {"peephole", peephole},
        {"regalloc", regalloc},
        {"schedule", schedule},
    };
    for (const auto &family : families)
        if (category == family.category)
            return family.executor(entry.name, operation, payload, options);
    return {};
}

namespace {

struct Invocation {
    const mlvm_catalog_entry &entry;
    std::string error;
    bool unavailable = false;
    bool allocation_failed = false;
};

mlvm_k_value *invoke(const char *operation, const mlvm_k_value *payload,
                     const mlvm_k_value *options, void *context, const char **error) noexcept
{
    auto &call = *static_cast<Invocation *>(context);
    try {
        try {
            if (auto value = execute(call.entry, operation, payload, options))
                return value.release();
            call.unavailable = true;
            call.error = std::string(call.entry.name) + "." + operation + " has no native implementation";
        } catch (const mlvm::ilkern::detail::Unavailable &exception) {
            call.unavailable = true;
            call.error = exception.what();
        } catch (const std::logic_error &exception) {
            call.error = exception.what();
        } catch (const std::runtime_error &exception) {
            call.error = exception.what();
        }
        *error = call.error.c_str();
    } catch (...) {
        call.allocation_failed = true;
    }
    return nullptr;
}

} // namespace
} // namespace mlvm::bekern::detail

extern "C" mlvm_k_value *mlvm_bekern_run(const char *name, const mlvm_k_value *payload,
                                         const mlvm_k_value *options)
{
    using namespace mlvm::bekern::detail;
    if (!name || (payload && payload->kind != MLVM_K_OBJECT) ||
        (options && options->kind != MLVM_K_OBJECT))
        return nullptr;
    if (!std::strncmp(name, "domainlet.", 10))
        name += 10;
    if (std::strncmp(name, "bekern.", 7))
        return nullptr;
    const auto *entry = mlvm_catalog_find(name);
    if (!entry)
        return nullptr;
    try {
        Invocation call{*entry, {}};
        mlvm_kernel kernel{};
        mlvm_k_value *metadata = nullptr;
        if (!mlvm_catalog_kernel(entry, invoke, &call, &kernel, &metadata))
            return nullptr;
        Value owned_metadata(metadata);
        auto envelope = owned(mlvm_kernel_run(&kernel, payload, options));
        if (call.allocation_failed)
            return nullptr;
        auto *result = get(envelope.get(), "result");
        auto *diagnostics = get(result, "diagnostics");
        if (diagnostics->as.array.len != 0) {
            auto *diagnostic = diagnostics->as.array.items[0];
            if (call.unavailable)
                put(diagnostic, "code", string("unimplemented-operation"));
            if (text(get(diagnostic, "code")) == "unsupported-operation")
                put(result, "value", object());
        }
        return envelope.release();
    } catch (...) {
        return nullptr;
    }
}
