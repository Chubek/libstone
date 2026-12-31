#include "MLVM/ffi/capabilities.h"
#include <dyninvoke/dyninvoke.h>

#include <cassert>
#include <cstdint>
#include <cstring>
#include <thread>

namespace {

struct Runtime {
    mlvm_ffi_context *context;
    int enters = 0, calls = 0, leaves = 0, failures = 0;
    bool enter_fail = false, fail = false, bad_result = false, leave_fail = false, reentry_blocked = false;
};

mlvm_ffi_status enter(void *user, void **cookie)
{
    auto *runtime = static_cast<Runtime *>(user);
    ++runtime->enters;
    runtime->reentry_blocked = mlvm_ffi_context_destroy(runtime->context) == MLVM_FFI_BUSY &&
        !mlvm_ffi_run(runtime->context, "langsys.ffi.callback_bridge", nullptr, nullptr);
    if (runtime->enter_fail)
        return MLVM_FFI_PROVIDER_ERROR;
    *cookie = runtime;
    return MLVM_FFI_OK;
}

mlvm_ffi_status invoke(void *user, void *cookie, const mlvm_k_value *arguments, mlvm_k_value **result)
{
    auto *runtime = static_cast<Runtime *>(user);
    assert(cookie == runtime);
    ++runtime->calls;
    if (runtime->fail)
        return MLVM_FFI_PROVIDER_ERROR;
    *result = runtime->bad_result ? mlvm_k_string("bad") :
        mlvm_k_integer(arguments->as.array.items[0]->as.integer + 1);
    return *result ? MLVM_FFI_OK : MLVM_FFI_NO_MEMORY;
}

mlvm_ffi_status leave(void *user, void *cookie, int success)
{
    auto *runtime = static_cast<Runtime *>(user);
    assert(cookie == runtime);
    ++runtime->leaves;
    runtime->failures += !success;
    return runtime->leave_fail ? MLVM_FFI_PROVIDER_ERROR : MLVM_FFI_OK;
}

struct CapturedState {
    mlvm_ffi_context *context;
    bool reentry_blocked = false;
};

void captured(void *user, const void *bytes, size_t count, void *receiver, void *result, void **args)
{
    assert(count == 2 && bytes && receiver);
    auto *state = static_cast<CapturedState *>(user);
    state->reentry_blocked = mlvm_ffi_resource_release(state->context, "entry") == MLVM_FFI_BUSY &&
        !mlvm_ffi_resource_address(state->context, "entry");
    const auto *capture = static_cast<const unsigned char *>(bytes);
    *static_cast<std::int32_t *>(result) = capture[0] + capture[1] +
        *static_cast<int *>(receiver) + *static_cast<std::int32_t *>(args[0]);
}

mlvm_k_value *record(const char *id)
{
    auto *result = mlvm_k_new(MLVM_K_OBJECT);
    assert(mlvm_k_put(result, "resource_id", mlvm_k_string(id)));
    return result;
}

void put(mlvm_k_value *value, const char *key, mlvm_k_value *child)
{
    assert(mlvm_k_put(value, key, child));
}

mlvm_k_value *run(mlvm_ffi_context *context, const char *kernel, const char *operation,
                  mlvm_k_value *payload, bool ok)
{
    auto *options = mlvm_k_new(MLVM_K_OBJECT);
    put(options, "operation", mlvm_k_string(operation));
    auto *envelope = mlvm_ffi_run(context, kernel, payload, options);
    mlvm_k_free(options);
    assert(envelope);
    const auto *result = mlvm_k_get(envelope, "result");
    const auto *state = mlvm_k_get(result, "status");
    assert(state && !std::strcmp(state->as.string, ok ? "ok" : "error"));
    return envelope;
}

void call(mlvm_ffi_context *context, const char *kernel, const char *operation,
          mlvm_k_value *payload, bool ok)
{
    auto *envelope = run(context, kernel, operation, payload, ok);
    mlvm_k_free(envelope);
    mlvm_k_free(payload);
}

void runtime_tests(mlvm_ffi_context *context, Runtime &runtime)
{
    constexpr auto kernel = "langsys.ffi.callback_bridge";
    const char *arguments[] = {"integer"};
    assert(mlvm_ffi_context_register_runtime(context, "runtime", "integer", 1, arguments,
                                              &runtime, enter, invoke, leave) == MLVM_FFI_OK);
    runtime.enter_fail = true;
    auto *failed_enter = record("enter_failure");
    put(failed_enter, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", failed_enter, false);
    assert(runtime.enters == 1 && runtime.leaves == 0);
    runtime.enter_fail = false;
    auto *start = record("frame");
    put(start, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", start, true);
    assert(runtime.enters == 2 && runtime.reentry_blocked);
    auto *other = record("other");
    put(other, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", other, false);
    std::thread wrong_thread([&] { call(context, kernel, "leave_runtime", record("frame"), false); });
    wrong_thread.join();
    assert(runtime.leaves == 0);
    auto *marshal = record("frame");
    auto *args = mlvm_k_new(MLVM_K_ARRAY);
    assert(mlvm_k_push(args, mlvm_k_integer(41)));
    put(marshal, "arguments", args);
    auto *result = run(context, kernel, "marshal_callback", marshal, true);
    const auto *value = mlvm_k_get(mlvm_k_get(mlvm_k_get(result, "result"), "value"), "value");
    assert(value && value->as.integer == 42);
    mlvm_k_free(result);
    mlvm_k_free(marshal);
    call(context, kernel, "leave_runtime", record("frame"), true);
    assert(runtime.calls == 1 && runtime.leaves == 1 && runtime.failures == 0);
    call(context, kernel, "leave_runtime", record("frame"), false);
    auto *stale = record("frame");
    put(stale, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", stale, false);

    start = record("invalid");
    put(start, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", start, true);
    marshal = record("invalid");
    args = mlvm_k_new(MLVM_K_ARRAY);
    assert(mlvm_k_push(args, mlvm_k_string("wrong")));
    put(marshal, "arguments", args);
    call(context, kernel, "marshal_callback", marshal, false);
    assert(runtime.leaves == 2 && runtime.failures == 1 && runtime.calls == 1);
    assert(mlvm_ffi_resource_release(context, "invalid") == MLVM_FFI_NOT_FOUND);

    start = record("failure");
    put(start, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", start, true);
    runtime.fail = true;
    marshal = record("failure");
    args = mlvm_k_new(MLVM_K_ARRAY);
    assert(mlvm_k_push(args, mlvm_k_integer(1)));
    put(marshal, "arguments", args);
    call(context, kernel, "marshal_callback", marshal, false);
    assert(runtime.leaves == 3 && runtime.failures == 2);

    runtime.fail = false;
    runtime.bad_result = true;
    start = record("bad_result");
    put(start, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", start, true);
    marshal = record("bad_result");
    args = mlvm_k_new(MLVM_K_ARRAY);
    assert(mlvm_k_push(args, mlvm_k_integer(1)));
    put(marshal, "arguments", args);
    call(context, kernel, "marshal_callback", marshal, false);
    assert(runtime.leaves == 4 && runtime.failures == 3);

    runtime.bad_result = false;
    runtime.leave_fail = true;
    start = record("leave_failure");
    put(start, "runtime_id", mlvm_k_string("runtime"));
    call(context, kernel, "enter_runtime", start, true);
    marshal = record("leave_failure");
    args = mlvm_k_new(MLVM_K_ARRAY);
    assert(mlvm_k_push(args, mlvm_k_integer(1)));
    put(marshal, "arguments", args);
    call(context, kernel, "marshal_callback", marshal, true);
    call(context, kernel, "leave_runtime", record("leave_failure"), false);
    assert(runtime.leaves == 5 && runtime.failures == 3);
    assert(mlvm_ffi_resource_release(context, "leave_failure") == MLVM_FFI_NOT_FOUND);
}

void closure_tests(mlvm_ffi_context *context, int &receiver, int &wrong, CapturedState &state)
{
    constexpr auto kernel = "langsys.ffi.closure_conversion";
    const char *arguments[] = {"i32"};
    assert(mlvm_ffi_context_register_captured_callback(context, "code", "i32", 1, arguments,
                                                        "counter", captured, &state) == MLVM_FFI_OK);
    assert(mlvm_ffi_context_register_receiver(context, "receiver", "counter", &receiver) == MLVM_FFI_OK);
    assert(mlvm_ffi_context_register_receiver(context, "wrong", "other", &wrong) == MLVM_FFI_OK);
    auto *capture = record("env");
    put(capture, "callback_id", mlvm_k_string("code"));
    auto *bytes = mlvm_k_new(MLVM_K_ARRAY);
    assert(mlvm_k_push(bytes, mlvm_k_integer(2)));
    assert(mlvm_k_push(bytes, mlvm_k_integer(3)));
    put(capture, "captures", bytes);
    auto *result = run(context, kernel, "capture_environment", capture, true);
    mlvm_k_free(result);
    bytes->as.array.items[0]->as.integer = 100;
    mlvm_k_free(capture);
    auto *entry = record("entry");
    put(entry, "environment_id", mlvm_k_string("env"));
    call(context, kernel, "emit_entry", entry, false);
    auto *adapt = record("env");
    put(adapt, "receiver_id", mlvm_k_string("wrong"));
    call(context, kernel, "adapt_receiver", adapt, false);
    adapt = record("env");
    put(adapt, "receiver_id", mlvm_k_string("receiver"));
    call(context, kernel, "adapt_receiver", adapt, true);
    entry = record("entry");
    put(entry, "environment_id", mlvm_k_string("env"));
    call(context, kernel, "emit_entry", entry, true);
    auto *function = reinterpret_cast<std::int32_t (*)(std::int32_t)>(
        mlvm_ffi_resource_address(context, "entry"));
    assert(function && function(27) == 42 && state.reentry_blocked);
    call(context, kernel, "release_environment", record("env"), false);
    adapt = record("env");
    put(adapt, "receiver_id", mlvm_k_string("receiver"));
    call(context, kernel, "adapt_receiver", adapt, false);
    assert(mlvm_ffi_context_destroy(context) == MLVM_FFI_BUSY);
    assert(mlvm_ffi_resource_release(context, "entry") == MLVM_FFI_OK);
    assert(!mlvm_ffi_resource_address(context, "entry"));
    call(context, kernel, "release_environment", record("env"), true);
    assert(mlvm_ffi_resource_release(context, "env") == MLVM_FFI_NOT_FOUND);
    capture = record("env");
    put(capture, "callback_id", mlvm_k_string("code"));
    put(capture, "captures", mlvm_k_new(MLVM_K_ARRAY));
    call(context, kernel, "capture_environment", capture, false);
}

} // namespace

int main()
{
    if (!dinv_abi_can_close_over(DINV_ABI_AUTO))
        return 77;
    auto *context = mlvm_ffi_context_create();
    assert(context);
    Runtime runtime{context};
    CapturedState state{context};
    int receiver = 10, wrong = 0;
    runtime_tests(context, runtime);
    closure_tests(context, receiver, wrong, state);
    assert(mlvm_ffi_context_destroy(context) == MLVM_FFI_OK);
}
