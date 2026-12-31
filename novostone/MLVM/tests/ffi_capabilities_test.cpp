#include "MLVM/ffi/capabilities.h"
#include <dyninvoke/dyninvoke.h>
#include <dynload/dynload.h>

#include <cassert>
#include <cstdint>
#include <cstring>

namespace {

struct State {
    int calls;
    int destroyed;
    int offset;
};

void callback(void *user, void *result, void **arguments)
{
    auto *state = static_cast<State *>(user);
    ++state->calls;
    *static_cast<std::int32_t *>(result) = *static_cast<std::int32_t *>(arguments[0]) + state->offset;
}

void destroy(void *user)
{
    ++static_cast<State *>(user)->destroyed;
}

mlvm_k_value *request(const char *id, const char *capability_key, const char *capability)
{
    auto *data = mlvm_k_new(MLVM_K_OBJECT);
    assert(mlvm_k_put(data, "resource_id", mlvm_k_string(id)));
    assert(mlvm_k_put(data, capability_key, mlvm_k_string(capability)));
    return data;
}

mlvm_k_value *execute(mlvm_ffi_context *context, const char *kernel, const char *operation,
                      mlvm_k_value *payload, bool ok)
{
    auto *options = mlvm_k_new(MLVM_K_OBJECT);
    assert(mlvm_k_put(options, "operation", mlvm_k_string(operation)));
    auto *result = mlvm_ffi_run(context, kernel, payload, options);
    mlvm_k_free(options);
    assert(result);
    const auto *envelope = mlvm_k_get(result, "result");
    const auto *status = mlvm_k_get(envelope, "status");
    assert(status && !std::strcmp(status->as.string, ok ? "ok" : "error"));
    return result;
}

} // namespace

int main()
{
    if (!dinv_abi_can_close_over(DINV_ABI_AUTO))
        return 77;
    auto *context = mlvm_ffi_context_create();
    assert(context);
    State state{0, 0, 7};
    const char *arguments[] = {"i32"};
    assert(mlvm_ffi_context_register_callback(context, "increment", "i32", 1, arguments,
                                               callback, &state, destroy) == MLVM_FFI_OK);
    assert(mlvm_ffi_context_register_callback(context, "increment", "i32", 1, arguments,
                                               callback, &state, destroy) == MLVM_FFI_INVALID);
    assert(state.destroyed == 0);

    auto *payload = request("cb", "callback_id", "increment");
    auto *envelope = execute(context, "langsys.ffi.callback_bridge", "emit_trampoline", payload, true);
    const auto *value = mlvm_k_get(mlvm_k_get(envelope, "result"), "value");
    assert(!std::strcmp(mlvm_k_get(value, "resource_id")->as.string, "cb"));
    assert(!mlvm_k_get(value, "address"));
    mlvm_k_free(envelope);
    auto *function = reinterpret_cast<std::int32_t (*)(std::int32_t)>(mlvm_ffi_resource_address(context, "cb"));
    assert(function && function(35) == 42 && state.calls == 1);
    assert(mlvm_ffi_context_destroy(context) == MLVM_FFI_BUSY);
    envelope = execute(context, "langsys.ffi.callback_bridge", "emit_trampoline", payload, false);
    mlvm_k_free(envelope);
    mlvm_k_free(payload);

    auto *alias_payload = request("cb2", "callback_id", "increment");
    envelope = execute(context, "ilkern.ffi", "bridge_callback", alias_payload, true);
    const auto *route = mlvm_k_get(mlvm_k_get(envelope, "result"), "value");
    assert(!std::strcmp(mlvm_k_get(route, "routed_operation")->as.string, "emit_trampoline"));
    mlvm_k_free(envelope);
    mlvm_k_free(alias_payload);
    auto *second = reinterpret_cast<std::int32_t (*)(std::int32_t)>(mlvm_ffi_resource_address(context, "cb2"));
    assert(second && second(1) == 8);

    tdyn_library_t *library = nullptr;
    assert(tdyn_library_open_self(TDYN_OPEN_NOW | TDYN_OPEN_LOCAL, &library) == TDYN_OK);
    assert(mlvm_ffi_context_register_library(context, "self", library) == MLVM_FFI_OK);
    auto *binding_request = request("fn", "library_id", "self");
    assert(mlvm_k_put(binding_request, "symbol", mlvm_k_string("strlen")));
    envelope = execute(context, "langsys.ffi.native_symbol", "bind_address", binding_request, true);
    mlvm_k_free(envelope);
    const auto native_strlen = reinterpret_cast<std::size_t (*)(const char *)>(
        mlvm_ffi_resource_address(context, "fn"));
    assert(native_strlen && native_strlen("four") == 4);
    assert(mlvm_ffi_resource_release(context, "fn") == MLVM_FFI_OK);
    assert(!mlvm_ffi_resource_address(context, "fn"));
    assert(mlvm_ffi_resource_release(context, "fn") == MLVM_FFI_NOT_FOUND);
    mlvm_k_free(binding_request);
    auto *missing = request("missing", "library_id", "self");
    assert(mlvm_k_put(missing, "symbol", mlvm_k_string("mlvm_definitely_missing_symbol")));
    envelope = execute(context, "langsys.ffi.native_symbol", "bind_address", missing, false);
    mlvm_k_free(envelope);
    assert(!mlvm_ffi_resource_address(context, "missing"));
    mlvm_k_free(missing);

    // Both closures have been quiesced before releasing the executable memory.
    assert(mlvm_ffi_resource_release(context, "cb") == MLVM_FFI_OK);
    assert(mlvm_ffi_resource_release(context, "cb2") == MLVM_FFI_OK);
    assert(mlvm_ffi_context_destroy(context) == MLVM_FFI_OK);
    assert(state.destroyed == 1);
    tdyn_library_close(library);
}
