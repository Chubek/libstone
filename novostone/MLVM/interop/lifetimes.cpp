#include "async_runtime.hpp"
#include "plugin_runtime.hpp"
#include "../catalog.h"

using namespace mlvm::ilkern::detail;

struct mlvm_interop_context {
    interop_lifetimes::PluginRuntime plugins;
    interop_lifetimes::EventLoop loop;

    mlvm_interop_context(long long id, size_t limit) : plugins(id), loop(id, limit) {}
};

namespace {

namespace lifetimes = interop_lifetimes;
using Text = lifetimes::Text;
using Node = lifetimes::Node;
constexpr Text async_kernel = "langsys.interop.async_bridge";
constexpr Text plugin_kernel = "langsys.interop.plugin_boundary";

bool valid_arguments(Node value) { return !value || value->kind == MLVM_K_OBJECT; }

mlvm_interop_context &require_context(mlvm_interop_context *context)
{
    if (!context)
        throw std::invalid_argument("operation requires an explicit host-owned MLVM interop context");
    return *context;
}

long long context_id()
{
    static std::atomic<long long> counter{0};
    auto value = counter.load(std::memory_order_relaxed);
    do {
        if (value == std::numeric_limits<long long>::max())
            throw std::runtime_error("interop context ID capacity exhausted");
    } while (!counter.compare_exchange_weak(value, value + 1, std::memory_order_relaxed));
    return value + 1;
}

template<typename Action>
mlvm_interop_lifetime_status checked(Action &&action) noexcept
{
    try {
        return action();
    } catch (const std::invalid_argument &) {
        return MLVM_INTEROP_LIFETIME_INVALID;
    } catch (...) {
        return MLVM_INTEROP_LIFETIME_FAILURE;
    }
}

struct Invocation {
    mlvm_interop_context *context;
    Text kernel;
    std::string error;
    bool unavailable = false;
};

mlvm_k_value *run(const char *operation, Node payload, Node, void *userdata, const char **error) noexcept
{
    auto &call = *static_cast<Invocation *>(userdata);
    try {
        try {
            const auto source = data(payload);
            if (call.kernel == plugin_kernel && Text(operation) == "negotiate_capabilities")
                return interop_kernels::negotiate_plugin(source).release();
            auto &context = require_context(call.context);
            if (call.kernel == async_kernel)
                return context.loop.execute(operation, source).release();
            return context.plugins.execute(operation, source).release();
        } catch (const Unavailable &exception) {
            call.unavailable = true;
            call.error = exception.what();
        } catch (const std::logic_error &exception) {
            call.error = exception.what();
        } catch (const std::runtime_error &exception) {
            call.error = exception.what();
        }
        *error = call.error.c_str();
    } catch (...) {}
    return nullptr;
}

template<typename Action>
mlvm_k_value *native_result(Action &&action) noexcept
{
    try {
        auto envelope = object();
        auto diagnostics = array();
        Value value;
        try {
            value = action();
        } catch (const Unavailable &error) {
            push(diagnostics.get(), lifetimes::interop_error("unimplemented-operation", error.what()));
        } catch (const std::logic_error &error) {
            push(diagnostics.get(), lifetimes::interop_error("invalid-input", error.what()));
        } catch (const std::runtime_error &error) {
            push(diagnostics.get(), lifetimes::interop_error("invalid-input", error.what()));
        }
        put(envelope.get(), "status", string(value ? "ok" : "error"));
        put(envelope.get(), "value", value ? std::move(value) : object());
        put(envelope.get(), "diagnostics", std::move(diagnostics));
        return envelope.release();
    } catch (...) {
        return nullptr;
    }
}

} // namespace

extern "C" mlvm_interop_context *mlvm_interop_context_create(size_t limit)
{
    if (limit == 0 || limit > 65536)
        return nullptr;
    try {
        return new mlvm_interop_context(context_id(), limit);
    } catch (...) {
        return nullptr;
    }
}

extern "C" mlvm_interop_lifetime_status mlvm_interop_context_destroy(mlvm_interop_context *context)
{
    if (!context || context->loop.inside_callback() || context->plugins.inside_callback())
        return MLVM_INTEROP_LIFETIME_INVALID;
    delete context;
    return MLVM_INTEROP_LIFETIME_OK;
}

extern "C" int mlvm_interop_task_cancelled(const mlvm_interop_task_control *control)
{
    return control && control->stop_requested.load();
}

extern "C" mlvm_interop_lifetime_status mlvm_interop_register_task(mlvm_interop_context *context,
                                    const char *name, mlvm_interop_task call, void *user_data)
{
    return checked([&] {
        return require_context(context).loop.register_task(name, call, user_data) ?
            MLVM_INTEROP_LIFETIME_OK : MLVM_INTEROP_LIFETIME_DUPLICATE;
    });
}

extern "C" mlvm_k_value *mlvm_interop_make_promise(mlvm_interop_context *context)
{
    try {
        return require_context(context).loop.make_promise().release();
    } catch (...) {
        return nullptr;
    }
}

extern "C" mlvm_interop_lifetime_status mlvm_interop_resolve_promise(mlvm_interop_context *context,
                                                                   Node future, Node outcome)
{
    return checked([&] {
        return require_context(context).loop.resolve(future, outcome) ?
            MLVM_INTEROP_LIFETIME_OK : MLVM_INTEROP_LIFETIME_NOT_PENDING;
    });
}

extern "C" mlvm_interop_lifetime_status mlvm_interop_forget_future(mlvm_interop_context *context, Node future)
{
    return checked([&] {
        return require_context(context).loop.forget(future) ?
            MLVM_INTEROP_LIFETIME_OK : MLVM_INTEROP_LIFETIME_NOT_PENDING;
    });
}

extern "C" mlvm_k_value *mlvm_interop_run(mlvm_interop_context *context, const char *kernel_name,
                                         Node payload, Node options)
{
    if (!kernel_name || !valid_arguments(payload) || !valid_arguments(options))
        return nullptr;
    auto name = Text(kernel_name);
    if (name.starts_with("domainlet."))
        name.remove_prefix(sizeof("domainlet.") - 1);
    if (name != async_kernel && name != plugin_kernel)
        return nullptr;
    try {
        const auto *entry = mlvm_catalog_find(name.data());
        if (!entry)
            return nullptr;
        mlvm_kernel kernel{};
        mlvm_k_value *metadata = nullptr;
        Invocation call{context, name, {}};
        if (!mlvm_catalog_kernel(entry, run, &call, &kernel, &metadata))
            return nullptr;
        Value owned_metadata(metadata);
        auto envelope = owned(mlvm_kernel_run(&kernel, payload, options));
        if (call.unavailable) {
            auto diagnostics = get(get(envelope.get(), "result"), "diagnostics");
            put(diagnostics->as.array.items[0], "code", string("unimplemented-operation"));
        }
        return envelope.release();
    } catch (...) {
        return nullptr;
    }
}

extern "C" mlvm_k_value *mlvm_interop_authorize_plugin(mlvm_interop_context *context, const char *path,
                                                       Node host, Node manifest)
{
    return native_result([&] { return require_context(context).plugins.authorize(path, host, manifest); });
}

extern "C" mlvm_k_value *mlvm_interop_invoke_plugin(mlvm_interop_context *context,
                                                    Node binding, const char *input)
{
    return native_result([&] { return require_context(context).plugins.invoke(binding, input); });
}
