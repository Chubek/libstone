#include "MLVM/ffi/capabilities.h"
#include "MLVM/ffi/unwind_provider.h"

#include <dynload/dynload.h>

#include <cassert>
#include <cstring>
#include <dlfcn.h>
#include <stdexcept>

struct TestEhBases { void *tbase, *dbase, *func; };
extern "C" void *_Unwind_Find_FDE(const void *, TestEhBases *);

namespace {

struct TestState {
    int calls = 0, cleanups = 0;
    bool throws = false;
};

int work(void *user)
{
    auto *state = static_cast<TestState *>(user);
    ++state->calls;
    if (state->throws)
        throw std::runtime_error("native fixture");
    return 42;
}

void cleanup(void *user)
{
    ++static_cast<TestState *>(user)->cleanups;
}

void put(mlvm_k_value *object, const char *key, mlvm_k_value *value)
{
    assert(mlvm_k_put(object, key, value));
}

mlvm_k_value *request(const char *id)
{
    auto *value = mlvm_k_new(MLVM_K_OBJECT);
    put(value, "resource_id", mlvm_k_string(id));
    put(value, "abi", mlvm_k_string(MLVM_FFI_UNWIND_PROFILE_NAME));
    return value;
}

void run(mlvm_ffi_context *context, const char *operation, mlvm_k_value *payload, bool ok,
         const char *error_code = nullptr)
{
    auto *options = mlvm_k_new(MLVM_K_OBJECT);
    put(options, "operation", mlvm_k_string(operation));
    auto *envelope = mlvm_ffi_run(context, "langsys.ffi.foreign_exception", payload, options);
    mlvm_k_free(options);
    mlvm_k_free(payload);
    assert(envelope);
    const auto *result = mlvm_k_get(envelope, "result");
    assert(!std::strcmp(mlvm_k_get(result, "status")->as.string, ok ? "ok" : "error"));
    if (error_code) {
        const auto *diagnostics = mlvm_k_get(result, "diagnostics");
        assert(diagnostics && diagnostics->as.array.len == 1);
        assert(!std::strcmp(mlvm_k_get(diagnostics->as.array.items[0], "code")->as.string, error_code));
    }
    if (ok) {
        const auto *value = mlvm_k_get(result, "value");
        assert(mlvm_k_get(value, "resource_id"));
        assert(!mlvm_k_get(value, "address"));
    }
    mlvm_k_free(envelope);
}

} // namespace

int main(int argc, char **argv)
{
    assert(argc == 3);
    tdyn_library_t *provider = nullptr;
    assert(tdyn_library_open(argv[1], TDYN_OPEN_NOW | TDYN_OPEN_LOCAL, &provider) == TDYN_OK);
    tdyn_library_t *decoy = nullptr;
    assert(tdyn_library_open(argv[2], TDYN_OPEN_NOW | TDYN_OPEN_LOCAL, &decoy) == TDYN_OK);
    auto *context = mlvm_ffi_context_create();
    assert(context);
    assert(mlvm_ffi_context_register_library(context, "provider", provider) == MLVM_FFI_OK);
    assert(mlvm_ffi_context_register_library(context, "decoy", decoy) == MLVM_FFI_OK);

    auto *impostor = request("impostor");
    put(impostor, "library_id", mlvm_k_string("decoy"));
    run(context, "install_personality", impostor, false);
    auto *bad = request("wrong_abi");
    put(bad, "abi", mlvm_k_string("amd64-windows"));
    put(bad, "library_id", mlvm_k_string("provider"));
    run(context, "install_personality", bad, false, "unimplemented-operation");
    auto *forged = request("forged");
    put(forged, "library_id", mlvm_k_string("provider"));
    put(forged, "address", mlvm_k_integer(1));
    run(context, "install_personality", forged, false);
    auto *install = request("profile");
    put(install, "library_id", mlvm_k_string("provider"));
    run(context, "install_personality", install, true);
    assert(mlvm_ffi_context_destroy(context) == MLVM_FFI_BUSY);
    auto *bad_symbol = request("bad_symbol");
    put(bad_symbol, "profile_id", mlvm_k_string("profile"));
    put(bad_symbol, "symbol", mlvm_k_string("unknown_symbol"));
    run(context, "build_landing_pad", bad_symbol, false);
    auto *build = request("pad");
    put(build, "profile_id", mlvm_k_string("profile"));
    put(build, "symbol", mlvm_k_string(MLVM_FFI_UNWIND_ENTRY_SYMBOL));
    run(context, "build_landing_pad", build, true);
    assert(mlvm_ffi_resource_release(context, "profile") == MLVM_FFI_BUSY);

    void *address = mlvm_ffi_resource_address(context, "pad");
    const auto landing = reinterpret_cast<mlvm_ffi_unwind_landing_pad>(address);
    assert(landing);
    TestEhBases active_bases{};
    assert(_Unwind_Find_FDE(address, &active_bases) && active_bases.func == address);
    TestState state;
    assert(landing(work, cleanup, &state) == 42);
    assert(state.calls == 1 && state.cleanups == 1);
    state.throws = true;
    try {
        landing(work, cleanup, &state);
        assert(false && "native C++ exception must cross the provider frame");
    } catch (const std::runtime_error &error) {
        assert(!std::strcmp(error.what(), "native fixture"));
    }
    assert(state.calls == 2 && state.cleanups == 2);
    assert(mlvm_ffi_resource_release(context, "pad") == MLVM_FFI_OK);
    assert(!mlvm_ffi_resource_address(context, "pad"));
    assert(mlvm_ffi_resource_release(context, "profile") == MLVM_FFI_OK);
    assert(mlvm_ffi_context_destroy(context) == MLVM_FFI_OK);
    // Drop the caller's final loader reference only after all profile/pad
    // resources and all invocations are gone; loader deregisters its image.
    tdyn_library_close(provider);
    tdyn_library_close(decoy);
    Dl_info info{};
    assert(!dladdr(address, &info));
    TestEhBases retired_bases{};
    assert(!_Unwind_Find_FDE(address, &retired_bases));
}
