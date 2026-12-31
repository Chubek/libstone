#include "capabilities.h"
#include "service_records.hpp"
#include "unwind_provider.h"
#include "../catalog.h"

#include <dyninvoke/dyninvoke.h>
#include <dynload/dynload.h>

#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <thread>
#include <vector>

#ifdef MLVM_FFI_ITANIUM_UNWIND
#if !defined(__linux__) || !defined(__x86_64__) || !defined(__GXX_ABI_VERSION)
#error "MLVM_FFI_ITANIUM_UNWIND requires the Linux AMD64 Itanium host ABI"
#endif
#include <dlfcn.h>
#include <filesystem>
struct mlvm_dwarf_eh_bases { void *tbase, *dbase, *func; };
extern "C" void *_Unwind_Find_FDE(const void *, mlvm_dwarf_eh_bases *);
#endif

namespace {

struct Callback {
    std::string result;
    std::vector<std::string> arguments;
    mlvm_ffi_host_callback function = nullptr;
    void *user = nullptr;
    mlvm_ffi_user_destructor destructor = nullptr;
    ~Callback() { if (destructor) destructor(user); }
};

struct Runtime {
    mlvm_k_kind result;
    std::vector<mlvm_k_kind> arguments;
    void *user;
    mlvm_ffi_runtime_enter enter;
    mlvm_ffi_runtime_invoke invoke;
    mlvm_ffi_runtime_leave leave;
};

struct CapturedCallback {
    std::string result;
    std::vector<std::string> arguments;
    std::string receiver_type;
    mlvm_ffi_captured_callback function;
    void *user;
};

struct Receiver {
    std::string type;
    void *value;
};

struct Environment {
    mlvm_ffi_context *context;
    CapturedCallback *callback;
    std::vector<unsigned char> bytes;
    Receiver *receiver = nullptr;
    size_t entries = 0;
};

struct CapturedEntry {
    Environment *environment;
    dinv_closure_t *closure = nullptr;
    void *entry = nullptr;
};

struct RuntimeFrame {
    Runtime *runtime;
    void *cookie;
    std::thread::id thread;
    bool marshalled = false;
};

struct UnwindProfile {
    void *entry;
    size_t pads = 0;
#ifdef MLVM_FFI_ITANIUM_UNWIND
    void *loader_reference = nullptr;
    ~UnwindProfile() { if (loader_reference) dlclose(loader_reference); }
#endif
};

struct UnwindPad {
    UnwindProfile *profile;
};

bool value_kind(const char *text, mlvm_k_kind &kind)
{
    if (!text) return false;
    if (!std::strcmp(text, "null")) kind = MLVM_K_NULL;
    else if (!std::strcmp(text, "bool")) kind = MLVM_K_BOOL;
    else if (!std::strcmp(text, "integer")) kind = MLVM_K_INTEGER;
    else if (!std::strcmp(text, "number")) kind = MLVM_K_NUMBER;
    else if (!std::strcmp(text, "string")) kind = MLVM_K_STRING;
    else return false;
    return true;
}

const dinv_type_t *type(const std::string &name)
{
    const dinv_type_t *result = nullptr;
    return dinv_type_for_name(name.c_str(), &result) == DINV_OK ? result : nullptr;
}

mlvm_ffi_status status(dinv_status_t value)
{
    switch (value) {
    case DINV_OK: return MLVM_FFI_OK;
    case DINV_INVALID_ARGUMENT: return MLVM_FFI_INVALID;
    case DINV_UNSUPPORTED: return MLVM_FFI_UNSUPPORTED;
    case DINV_NOT_FOUND: return MLVM_FFI_NOT_FOUND;
    case DINV_NO_MEMORY: return MLVM_FFI_NO_MEMORY;
    default: return MLVM_FFI_PROVIDER_ERROR;
    }
}

void dispatch(dinv_cif_t *, void *result, void **args, void *user)
{
    auto *callback = static_cast<Callback *>(user);
    callback->function(callback->user, result, args);
}

void dispatch_captured(dinv_cif_t *, void *result, void **args, void *user)
;

} // namespace

struct mlvm_ffi_context {
    std::map<std::string, std::unique_ptr<Callback>, std::less<>> callbacks;
    std::map<std::string, tdyn_library_t *, std::less<>> libraries;
    std::map<std::string, std::unique_ptr<Runtime>, std::less<>> runtimes;
    std::map<std::string, std::unique_ptr<CapturedCallback>, std::less<>> captured_callbacks;
    std::map<std::string, Receiver, std::less<>> receivers;
    struct Resource {
        mlvm_ffi_binding *binding = nullptr;
        mlvm_ffi_closure *closure = nullptr;
        std::unique_ptr<Environment> environment;
        std::unique_ptr<CapturedEntry> captured_entry;
        std::unique_ptr<RuntimeFrame> frame;
        std::unique_ptr<UnwindProfile> unwind_profile;
        std::unique_ptr<UnwindPad> unwind_pad;
        bool retired = false;
    };
    std::map<std::string, Resource, std::less<>> named_resources;
    size_t resources = 0;
    bool in_hook = false;
    bool frame_active = false;
};

struct mlvm_ffi_binding {
    mlvm_ffi_context *context;
    void *address;
};

struct mlvm_ffi_closure {
    mlvm_ffi_context *context;
    dinv_closure_t *closure;
    void *entry;
};

namespace {

struct HookGuard {
    mlvm_ffi_context *context;
    bool previous;
    explicit HookGuard(mlvm_ffi_context *value) : context(value), previous(value->in_hook) { context->in_hook = true; }
    ~HookGuard() { context->in_hook = previous; }
};

void dispatch_captured(dinv_cif_t *, void *result, void **args, void *user)
{
    auto *entry = static_cast<CapturedEntry *>(user);
    auto *environment = entry->environment;
    HookGuard guard(environment->context);
    environment->callback->function(environment->callback->user,
        environment->bytes.empty() ? nullptr : environment->bytes.data(), environment->bytes.size(),
        environment->receiver ? environment->receiver->value : nullptr, result, args);
}

mlvm_ffi_status leave_frame(mlvm_ffi_context *context, mlvm_ffi_context::Resource &resource, bool success)
{
    auto &frame = *resource.frame;
    mlvm_ffi_status result;
    {
        HookGuard guard(context);
        try { result = frame.runtime->leave(frame.runtime->user, frame.cookie, success); }
        catch (...) { result = MLVM_FFI_PROVIDER_ERROR; }
    }
    resource.frame.reset();
    resource.retired = true;
    context->frame_active = false;
    --context->resources;
    return result;
}

} // namespace

extern "C" mlvm_ffi_context *mlvm_ffi_context_create(void)
{
    return new (std::nothrow) mlvm_ffi_context;
}

extern "C" mlvm_ffi_status mlvm_ffi_context_destroy(mlvm_ffi_context *context)
{
    if (!context)
        return MLVM_FFI_INVALID;
    if (context->resources || context->in_hook || context->frame_active)
        return MLVM_FFI_BUSY;
    // User destructors cannot re-enter a context whose members are being freed.
    context->in_hook = true;
    delete context;
    return MLVM_FFI_OK;
}

extern "C" mlvm_ffi_status mlvm_ffi_context_register_library(
    mlvm_ffi_context *context, const char *id, void *provider_library)
{
    if (!context || !id || !*id || !provider_library)
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    try {
        return context->libraries.emplace(id, static_cast<tdyn_library_t *>(provider_library)).second
            ? MLVM_FFI_OK : MLVM_FFI_INVALID;
    } catch (const std::bad_alloc &) { return MLVM_FFI_NO_MEMORY; }
    catch (...) { return MLVM_FFI_PROVIDER_ERROR; }
}

extern "C" mlvm_ffi_status mlvm_ffi_context_register_callback(
    mlvm_ffi_context *context, const char *id, const char *result_type,
    size_t argument_count, const char *const *argument_types,
    mlvm_ffi_host_callback function, void *user, mlvm_ffi_user_destructor destructor)
{
    if (!context || !id || !*id || !result_type || !function ||
        (argument_count && !argument_types) || argument_count > 128)
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    try {
        auto callback = std::make_unique<Callback>();
        callback->result = result_type;
        if (!type(callback->result))
            return MLVM_FFI_INVALID;
        for (size_t i = 0; i < argument_count; ++i) {
            if (!argument_types[i] || !*argument_types[i])
                return MLVM_FFI_INVALID;
            callback->arguments.emplace_back(argument_types[i]);
            const auto *descriptor = type(callback->arguments.back());
            if (!descriptor || descriptor->kind == DINV_VOID || descriptor->kind == DINV_STRUCT)
                return MLVM_FFI_INVALID;
        }
        callback->function = function;
        callback->user = user;
        // Transfer ownership only after insertion succeeds.
        const auto [entry, inserted] = context->callbacks.emplace(id, std::move(callback));
        if (!inserted)
            return MLVM_FFI_INVALID;
        entry->second->destructor = destructor;
        return MLVM_FFI_OK;
    } catch (const std::bad_alloc &) { return MLVM_FFI_NO_MEMORY; }
    catch (...) { return MLVM_FFI_PROVIDER_ERROR; }
}

extern "C" mlvm_ffi_status mlvm_ffi_context_register_runtime(
    mlvm_ffi_context *context, const char *id, const char *result_kind,
    size_t argument_count, const char *const *argument_kinds, void *user,
    mlvm_ffi_runtime_enter enter, mlvm_ffi_runtime_invoke invoke, mlvm_ffi_runtime_leave leave)
{
    if (!context || !id || !*id || !result_kind || !enter || !invoke || !leave ||
        (argument_count && !argument_kinds) || argument_count > 128)
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    try {
        auto runtime = std::make_unique<Runtime>();
        if (!value_kind(result_kind, runtime->result)) return MLVM_FFI_INVALID;
        for (size_t i = 0; i < argument_count; ++i) {
            mlvm_k_kind kind;
            if (!value_kind(argument_kinds[i], kind)) return MLVM_FFI_INVALID;
            runtime->arguments.push_back(kind);
        }
        runtime->user = user;
        runtime->enter = enter;
        runtime->invoke = invoke;
        runtime->leave = leave;
        return context->runtimes.emplace(id, std::move(runtime)).second ? MLVM_FFI_OK : MLVM_FFI_INVALID;
    } catch (const std::bad_alloc &) { return MLVM_FFI_NO_MEMORY; }
    catch (...) { return MLVM_FFI_PROVIDER_ERROR; }
}

extern "C" mlvm_ffi_status mlvm_ffi_context_register_captured_callback(
    mlvm_ffi_context *context, const char *id, const char *result_type, size_t count,
    const char *const *arguments, const char *receiver_type,
    mlvm_ffi_captured_callback function, void *user)
{
    if (!context || !id || !*id || !result_type || !function || count > 128 ||
        (count && !arguments) || (receiver_type && !*receiver_type))
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    try {
        auto callback = std::make_unique<CapturedCallback>();
        callback->result = result_type;
        if (!type(callback->result)) return MLVM_FFI_INVALID;
        for (size_t i = 0; i < count; ++i) {
            if (!arguments[i] || !*arguments[i]) return MLVM_FFI_INVALID;
            callback->arguments.emplace_back(arguments[i]);
            const auto *descriptor = type(callback->arguments.back());
            if (!descriptor || descriptor->kind == DINV_VOID || descriptor->kind == DINV_STRUCT)
                return MLVM_FFI_INVALID;
        }
        if (receiver_type) callback->receiver_type = receiver_type;
        callback->function = function;
        callback->user = user;
        return context->captured_callbacks.emplace(id, std::move(callback)).second ? MLVM_FFI_OK : MLVM_FFI_INVALID;
    } catch (const std::bad_alloc &) { return MLVM_FFI_NO_MEMORY; }
    catch (...) { return MLVM_FFI_PROVIDER_ERROR; }
}

extern "C" mlvm_ffi_status mlvm_ffi_context_register_receiver(
    mlvm_ffi_context *context, const char *id, const char *type_name, void *receiver)
{
    if (!context || !id || !*id || !type_name || !*type_name || !receiver)
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    try {
        return context->receivers.emplace(id, Receiver{type_name, receiver}).second ? MLVM_FFI_OK : MLVM_FFI_INVALID;
    } catch (const std::bad_alloc &) { return MLVM_FFI_NO_MEMORY; }
    catch (...) { return MLVM_FFI_PROVIDER_ERROR; }
}

extern "C" mlvm_ffi_status mlvm_ffi_bind_symbol(mlvm_ffi_context *context, const char *library_id,
                                                 const char *symbol, const char *version,
                                                 mlvm_ffi_binding **out)
{
    if (out)
        *out = nullptr;
    if (!context || !library_id || !*library_id || !symbol || !*symbol || !out ||
        (version && !*version))
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    const auto library = context->libraries.find(library_id);
    if (library == context->libraries.end())
        return MLVM_FFI_NOT_FOUND;
    void *address = nullptr;
    const auto result = version ? tdyn_library_symbol_version(library->second, symbol, version, &address)
                                : tdyn_library_symbol(library->second, symbol, &address);
    if (result != TDYN_OK)
        return result == TDYN_NOT_FOUND ? MLVM_FFI_NOT_FOUND :
               result == TDYN_UNSUPPORTED ? MLVM_FFI_UNSUPPORTED : MLVM_FFI_PROVIDER_ERROR;
    if (!address)
        return MLVM_FFI_NOT_FOUND;
    auto binding = std::unique_ptr<mlvm_ffi_binding>(new (std::nothrow) mlvm_ffi_binding{context, address});
    if (!binding)
        return MLVM_FFI_NO_MEMORY;
    ++context->resources;
    *out = binding.release();
    return MLVM_FFI_OK;
}

extern "C" void *mlvm_ffi_binding_address(const mlvm_ffi_binding *binding)
{
    return binding ? binding->address : nullptr;
}

extern "C" void mlvm_ffi_binding_destroy(mlvm_ffi_binding *binding)
{
    if (!binding)
        return;
    if (binding->context->in_hook)
        return;
    --binding->context->resources;
    delete binding;
}

extern "C" mlvm_ffi_status mlvm_ffi_closure_create(mlvm_ffi_context *context, const char *callback_id,
                                                    mlvm_ffi_closure **out)
{
    if (out)
        *out = nullptr;
    if (!context || !callback_id || !*callback_id || !out)
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    try {
        const auto found = context->callbacks.find(callback_id);
        if (found == context->callbacks.end())
            return MLVM_FFI_NOT_FOUND;
        if (!dinv_abi_can_close_over(DINV_ABI_AUTO))
            return MLVM_FFI_UNSUPPORTED;
        auto *callback = found->second.get();
        std::vector<const dinv_type_t *> arguments;
        for (const auto &name : callback->arguments)
            arguments.push_back(type(name));
        dinv_cif_t *cif_raw = nullptr;
        const auto created = dinv_cif_create(DINV_ABI_AUTO, type(callback->result),
                                              arguments.size(), arguments.data(), &cif_raw);
        if (created != DINV_OK)
            return status(created);
        const std::unique_ptr<dinv_cif_t, decltype(&dinv_cif_destroy)> cif(cif_raw, dinv_cif_destroy);
        dinv_closure_t *closure_raw = nullptr;
        void *entry = nullptr;
        const auto closed = dinv_closure_create(cif.get(), dispatch, callback, &closure_raw, &entry);
        if (closed != DINV_OK)
            return status(closed);
        std::unique_ptr<dinv_closure_t, decltype(&dinv_closure_destroy)> closure(closure_raw, dinv_closure_destroy);
        auto output = std::unique_ptr<mlvm_ffi_closure>(
            new (std::nothrow) mlvm_ffi_closure{context, closure.get(), entry});
        if (!output)
            return MLVM_FFI_NO_MEMORY;
        ++context->resources;
        closure.release();
        *out = output.release();
        return MLVM_FFI_OK;
    } catch (const std::bad_alloc &) { return MLVM_FFI_NO_MEMORY; }
    catch (...) { return MLVM_FFI_PROVIDER_ERROR; }
}

extern "C" void *mlvm_ffi_closure_entry(const mlvm_ffi_closure *closure)
{
    return closure ? closure->entry : nullptr;
}

extern "C" void mlvm_ffi_closure_destroy(mlvm_ffi_closure *closure)
{
    if (!closure)
        return;
    if (closure->context->in_hook)
        return;
    dinv_closure_destroy(closure->closure);
    --closure->context->resources;
    delete closure;
}

extern "C" const char *mlvm_ffi_status_string(mlvm_ffi_status value)
{
    switch (value) {
    case MLVM_FFI_OK: return "ok";
    case MLVM_FFI_INVALID: return "invalid argument";
    case MLVM_FFI_UNSUPPORTED: return "unsupported provider or ABI";
    case MLVM_FFI_NOT_FOUND: return "capability or symbol not found";
    case MLVM_FFI_BUSY: return "capabilities remain live";
    case MLVM_FFI_PROVIDER_ERROR: return "provider error";
    case MLVM_FFI_NO_MEMORY: return "out of memory";
    }
    return "unknown status";
}

namespace {

const char *string_member(const mlvm_k_value *record, const char *key)
{
    const auto *value = mlvm_k_get(record, key);
    return value && value->kind == MLVM_K_STRING && *value->as.string ? value->as.string : nullptr;
}

struct NativeCall {
    mlvm_ffi_context *context;
    bool alias;
    std::string_view kernel;
    std::string created;
    std::string pending_frame;
};

#ifdef MLVM_FFI_ITANIUM_UNWIND
struct ProbeState { int calls = 0, cleanups = 0; bool should_throw = false; };
struct ProbeException {};
struct ReleaseLoaderReference {
    void operator()(void *handle) const noexcept { if (handle) dlclose(handle); }
};

int unwind_probe_work(void *value)
{
    auto *state = static_cast<ProbeState *>(value);
    ++state->calls;
    if (state->should_throw)
        throw ProbeException{};
    return 73;
}

void unwind_probe_cleanup(void *value)
{
    ++static_cast<ProbeState *>(value)->cleanups;
}

bool independently_test_unwind(void *entry)
{
    auto boundary = reinterpret_cast<mlvm_ffi_unwind_landing_pad>(entry);
    ProbeState state;
    if (boundary(unwind_probe_work, unwind_probe_cleanup, &state) != 73 ||
        state.calls != 1 || state.cleanups != 1)
        return false;
    state.should_throw = true;
    try {
        boundary(unwind_probe_work, unwind_probe_cleanup, &state);
    } catch (const ProbeException &) {
        return state.calls == 2 && state.cleanups == 2;
    } catch (...) {
        return false;
    }
    return false;
}
#endif

mlvm_k_value *unwind_execute(NativeCall &call, const char *operation, const mlvm_k_value *source,
                             const char **error)
{
#ifndef MLVM_FFI_ITANIUM_UNWIND
    (void)call; (void)operation; (void)source;
    *error = MLVM_K_UNIMPLEMENTED;
    return nullptr;
#else
    using namespace mlvm::ilkern::detail;
    const auto *id = string_member(source, "resource_id");
    const auto *abi = string_member(source, "abi");
    for (const auto *key : {"address", "pointer", "personality", "fde", "image"}) {
        if (mlvm_k_get(source, key)) {
            *error = "unwind requests cannot provide raw addresses or frame images";
            return nullptr;
        }
    }
    if (!id || !abi) {
        *error = "a resource_id and the supported Itanium ABI profile are required";
        return nullptr;
    }
    if (std::strcmp(abi, MLVM_FFI_UNWIND_PROFILE_NAME)) {
        *error = MLVM_K_UNIMPLEMENTED;
        return nullptr;
    }
    if (call.context->named_resources.contains(id) || call.context->named_resources.size() >= 4096) {
        *error = "FFI resource id already used or context resource limit reached";
        return nullptr;
    }
    auto response = object();
    put(response.get(), "resource_id", string(id));
    if (!std::strcmp(operation, "install_personality")) {
        const auto *library_id = string_member(source, "library_id");
        const auto library = library_id ? call.context->libraries.find(library_id) : call.context->libraries.end();
        if (library == call.context->libraries.end() || !tdyn_library_is_native_loaded(library->second)) {
            *error = "an already-loaded caller-authorized provider library is required";
            return nullptr;
        }
        void *entry = nullptr, *version = nullptr;
        if (tdyn_library_symbol(library->second, MLVM_FFI_UNWIND_ENTRY_SYMBOL, &entry) != TDYN_OK ||
            tdyn_library_symbol(library->second, MLVM_FFI_UNWIND_ABI_SYMBOL, &version) != TDYN_OK ||
            !entry || !version) {
            *error = "library does not export the approved unwind provider interface";
            return nullptr;
        }
        Dl_info entry_info{}, version_info{};
        std::error_code file_error;
        const auto *library_path = tdyn_library_path(library->second);
        if (!library_path || !*library_path || !dladdr(entry, &entry_info) ||
            !dladdr(version, &version_info) ||
            !entry_info.dli_fname || entry_info.dli_fbase != version_info.dli_fbase ||
            !std::filesystem::equivalent(library_path, entry_info.dli_fname, file_error) || file_error) {
            *error = "unwind symbols must belong to the authorized provider library";
            return nullptr;
        }
        // Pin the already-loaded, caller-authorized DSO; never open a new
        // path or deserialize a native address from the request.
        void *reference = dlopen(library_path, RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);
        if (!reference) {
            *error = "cannot retain the loaded unwind provider";
            return nullptr;
        }
        std::unique_ptr<void, ReleaseLoaderReference> pin(reference);
        mlvm_dwarf_eh_bases bases{};
        if (!_Unwind_Find_FDE(entry, &bases) || bases.func != entry) {
            *error = "provider cleanup entry has no loader-registered unwind frame";
            return nullptr;
        }
        const auto get_version = reinterpret_cast<uint32_t (*)()>(version);
        bool validated;
        {
            HookGuard guard(call.context);
            validated = get_version() == MLVM_FFI_UNWIND_PROFILE_ABI && independently_test_unwind(entry);
        }
        if (!validated) {
            *error = "unwind provider ABI or executable normal/exception self-test failed";
            return nullptr;
        }
        auto profile = std::make_unique<UnwindProfile>();
        profile->entry = entry;
        profile->loader_reference = pin.release();
        auto [slot, inserted] = call.context->named_resources.emplace(id, mlvm_ffi_context::Resource{});
        if (!inserted) { *error = "FFI resource id already used"; return nullptr; }
        try { call.created = id; }
        catch (...) { call.context->named_resources.erase(slot); throw; }
        slot->second.unwind_profile = std::move(profile);
        ++call.context->resources;
        put(response.get(), "provider", string(MLVM_FFI_UNWIND_PROFILE_NAME));
        return response.release();
    }
    if (!std::strcmp(operation, "build_landing_pad")) {
        const auto *profile_id = string_member(source, "profile_id");
        const auto *symbol = string_member(source, "symbol");
        if (!profile_id || !symbol || std::strcmp(symbol, MLVM_FFI_UNWIND_ENTRY_SYMBOL)) {
            *error = "the installed profile and approved landing-pad symbol are required";
            return nullptr;
        }
        const auto owner = call.context->named_resources.find(profile_id);
        if (owner == call.context->named_resources.end() || owner->second.retired ||
            !owner->second.unwind_profile) {
            *error = "installed unwind profile not found";
            return nullptr;
        }
        auto pad = std::make_unique<UnwindPad>();
        pad->profile = owner->second.unwind_profile.get();
        auto [slot, inserted] = call.context->named_resources.emplace(id, mlvm_ffi_context::Resource{});
        if (!inserted) { *error = "FFI resource id already used"; return nullptr; }
        try { call.created = id; }
        catch (...) { call.context->named_resources.erase(slot); throw; }
        ++pad->profile->pads;
        slot->second.unwind_pad = std::move(pad);
        ++call.context->resources;
        return response.release();
    }
    *error = MLVM_K_UNIMPLEMENTED;
    return nullptr;
#endif
}

mlvm_k_value *lifetime_execute(NativeCall &call, const char *operation, const mlvm_k_value *source,
                               const char **error)
{
    using namespace mlvm::ilkern::detail;
    auto *context = call.context;
    const auto *id = string_member(source, "resource_id");
    if (!id) { *error = "missing resource_id"; return nullptr; }
    const std::string_view op(operation);
    auto found = context->named_resources.find(id);
    const bool is_runtime = call.kernel == "langsys.ffi.callback_bridge";
    const bool create = (is_runtime && op == "enter_runtime") ||
                        (!is_runtime && (op == "capture_environment" || op == "emit_entry"));
    if (create && found != context->named_resources.end()) {
        *error = "FFI resource id already used"; return nullptr;
    }
    if (!create && (found == context->named_resources.end() || found->second.retired)) {
        *error = "FFI resource id not found"; return nullptr;
    }
    if (create && context->named_resources.size() >= 4096) {
        *error = "FFI context resource limit reached"; return nullptr;
    }
    auto response = object();
    put(response.get(), "resource_id", string(id));
    if (is_runtime && op == "enter_runtime") {
        const auto *runtime_id = string_member(source, "runtime_id");
        const auto runtime = runtime_id ? context->runtimes.find(runtime_id) : context->runtimes.end();
        if (runtime == context->runtimes.end()) { *error = "runtime capability not found"; return nullptr; }
        if (context->frame_active) { *error = "runtime frame already active"; return nullptr; }
        auto frame = std::make_unique<RuntimeFrame>();
        frame->runtime = runtime->second.get();
        frame->thread = std::this_thread::get_id();
        frame->cookie = nullptr;
        auto [slot, inserted] = context->named_resources.emplace(id, mlvm_ffi_context::Resource{});
        if (!inserted) { *error = "FFI resource id already used"; return nullptr; }
        try { call.created = id; }
        catch (...) { context->named_resources.erase(slot); throw; }
        mlvm_ffi_status status;
        {
            HookGuard guard(context);
            try { status = frame->runtime->enter(frame->runtime->user, &frame->cookie); }
            catch (...) { status = MLVM_FFI_PROVIDER_ERROR; }
        }
        if (status != MLVM_FFI_OK) {
            context->named_resources.erase(slot);
            call.created.clear();
            *error = mlvm_ffi_status_string(status); return nullptr;
        }
        slot->second.frame = std::move(frame);
        context->frame_active = true;
        ++context->resources;
        return response.release();
    }
    if (is_runtime && (op == "marshal_callback" || op == "leave_runtime")) {
        auto &resource = found->second;
        if (!resource.frame || resource.frame->thread != std::this_thread::get_id()) {
            *error = "runtime frame is absent or belongs to another thread"; return nullptr;
        }
        auto &frame = *resource.frame;
        if (op == "leave_runtime") {
            if (!frame.marshalled) {
                leave_frame(context, resource, false);
                *error = "runtime frame was not marshalled"; return nullptr;
            }
            const auto result = leave_frame(context, resource, true);
            if (result != MLVM_FFI_OK) { *error = mlvm_ffi_status_string(result); return nullptr; }
            return response.release();
        }
        if (frame.marshalled) {
            leave_frame(context, resource, false);
            *error = "runtime frame already marshalled"; return nullptr;
        }
        const auto *arguments = mlvm_k_get(source, "arguments");
        if (!arguments || arguments->kind != MLVM_K_ARRAY ||
            arguments->as.array.len != frame.runtime->arguments.size()) {
            leave_frame(context, resource, false);
            *error = "runtime arguments do not match signature"; return nullptr;
        }
        for (size_t i = 0; i < arguments->as.array.len; ++i) {
            if (!arguments->as.array.items[i] || arguments->as.array.items[i]->kind != frame.runtime->arguments[i]) {
                leave_frame(context, resource, false);
                *error = "runtime argument kind does not match signature"; return nullptr;
            }
        }
        try { call.pending_frame = id; }
        catch (...) { leave_frame(context, resource, false); throw; }
        mlvm_k_value *returned = nullptr;
        mlvm_ffi_status status;
        {
            HookGuard guard(context);
            try { status = frame.runtime->invoke(frame.runtime->user, frame.cookie, arguments, &returned); }
            catch (...) { status = MLVM_FFI_PROVIDER_ERROR; }
        }
        Value result(returned);
        if (status != MLVM_FFI_OK || !result || result->kind != frame.runtime->result) {
            leave_frame(context, resource, false);
            *error = status != MLVM_FFI_OK ? mlvm_ffi_status_string(status) : "invalid runtime callback result";
            return nullptr;
        }
        try { put(response.get(), "value", std::move(result)); }
        catch (...) { leave_frame(context, resource, false); throw; }
        frame.marshalled = true;
        return response.release();
    }
    if (!is_runtime && op == "capture_environment") {
        const auto *callback_id = string_member(source, "callback_id");
        const auto callback = callback_id ? context->captured_callbacks.find(callback_id) : context->captured_callbacks.end();
        const auto *bytes = mlvm_k_get(source, "captures");
        if (callback == context->captured_callbacks.end() || !bytes || bytes->kind != MLVM_K_ARRAY ||
            bytes->as.array.len > 65536) {
            *error = "invalid captured callback or byte array"; return nullptr;
        }
        auto environment = std::make_unique<Environment>();
        environment->context = context;
        environment->callback = callback->second.get();
        environment->bytes.reserve(bytes->as.array.len);
        for (size_t i = 0; i < bytes->as.array.len; ++i) {
            const auto *byte = bytes->as.array.items[i];
            if (!byte || byte->kind != MLVM_K_INTEGER || byte->as.integer < 0 || byte->as.integer > 255) {
                *error = "capture must be an array of bytes"; return nullptr;
            }
            environment->bytes.push_back(static_cast<unsigned char>(byte->as.integer));
        }
        auto [slot, inserted] = context->named_resources.emplace(id, mlvm_ffi_context::Resource{});
        if (!inserted) { *error = "FFI resource id already used"; return nullptr; }
        try { call.created = id; }
        catch (...) { context->named_resources.erase(slot); throw; }
        slot->second.environment = std::move(environment);
        ++context->resources;
        return response.release();
    }
    if (!is_runtime && op == "adapt_receiver") {
        auto &resource = found->second;
        const auto *receiver_id = string_member(source, "receiver_id");
        const auto receiver = receiver_id ? context->receivers.find(receiver_id) : context->receivers.end();
        if (!resource.environment || receiver == context->receivers.end() ||
            resource.environment->callback->receiver_type.empty() ||
            resource.environment->callback->receiver_type != receiver->second.type) {
            *error = "receiver capability has the wrong type"; return nullptr;
        }
        if (resource.environment->entries) { *error = "cannot adapt an environment with live entries"; return nullptr; }
        resource.environment->receiver = &receiver->second;
        return response.release();
    }
    if (!is_runtime && op == "emit_entry") {
        const auto *environment_id = string_member(source, "environment_id");
        const auto owner = environment_id ? context->named_resources.find(environment_id) : context->named_resources.end();
        if (owner == context->named_resources.end() || owner->second.retired || !owner->second.environment) {
            *error = "capture environment not found"; return nullptr;
        }
        auto *environment = owner->second.environment.get();
        if (!environment->callback->receiver_type.empty() && !environment->receiver) {
            *error = "captured callback requires a typed receiver"; return nullptr;
        }
        if (!dinv_abi_can_close_over(DINV_ABI_AUTO)) { *error = MLVM_K_UNIMPLEMENTED; return nullptr; }
        auto entry = std::make_unique<CapturedEntry>();
        entry->environment = environment;
        std::vector<const dinv_type_t *> arguments;
        for (const auto &name : environment->callback->arguments) arguments.push_back(type(name));
        dinv_cif_t *raw = nullptr;
        auto status_code = dinv_cif_create(DINV_ABI_AUTO, type(environment->callback->result),
                                           arguments.size(), arguments.data(), &raw);
        if (status_code != DINV_OK) { *error = mlvm_ffi_status_string(status(status_code)); return nullptr; }
        const std::unique_ptr<dinv_cif_t, decltype(&dinv_cif_destroy)> cif(raw, dinv_cif_destroy);
        status_code = dinv_closure_create(cif.get(), dispatch_captured, entry.get(), &entry->closure, &entry->entry);
        if (status_code != DINV_OK) { *error = mlvm_ffi_status_string(status(status_code)); return nullptr; }
        std::unique_ptr<dinv_closure_t, decltype(&dinv_closure_destroy)> guard(entry->closure, dinv_closure_destroy);
        auto [slot, inserted] = context->named_resources.emplace(id, mlvm_ffi_context::Resource{});
        if (!inserted) { *error = "FFI resource id already used"; return nullptr; }
        try { call.created = id; }
        catch (...) { context->named_resources.erase(slot); throw; }
        slot->second.captured_entry = std::move(entry);
        guard.release();
        ++environment->entries;
        ++context->resources;
        return response.release();
    }
    if (!is_runtime && op == "release_environment") {
        if (!found->second.environment) { *error = "resource is not a capture environment"; return nullptr; }
        const auto result = mlvm_ffi_resource_release(context, id);
        if (result != MLVM_FFI_OK) { *error = mlvm_ffi_status_string(result); return nullptr; }
        return response.release();
    }
    *error = MLVM_K_UNIMPLEMENTED;
    return nullptr;
}

mlvm_k_value *native_catalog_execute(const char *operation, const mlvm_k_value *payload,
                                   const mlvm_k_value *, void *data, const char **error)
{
    auto *call = static_cast<NativeCall *>(data);
    const auto *source = mlvm_k_get(payload, "data");
    if (!source) source = payload;
    if (call->kernel == "langsys.ffi.foreign_exception" &&
        (!std::strcmp(operation, "install_personality") || !std::strcmp(operation, "build_landing_pad"))) {
        try { return unwind_execute(*call, operation, source, error); }
        catch (const std::bad_alloc &) { return nullptr; }
        catch (...) { *error = "native unwind provider verification failed"; return nullptr; }
    }
    if ((call->kernel == "langsys.ffi.callback_bridge" &&
         (!std::strcmp(operation, "enter_runtime") || !std::strcmp(operation, "marshal_callback") ||
          !std::strcmp(operation, "leave_runtime"))) ||
        call->kernel == "langsys.ffi.closure_conversion") {
        try { return lifetime_execute(*call, operation, source, error); }
        catch (const std::bad_alloc &) { return nullptr; }
        catch (...) { *error = "native FFI capability operation failed"; return nullptr; }
    }
    const bool closure = !std::strcmp(operation, "emit_trampoline") ||
                         (call->alias && !std::strcmp(operation, "bridge_callback"));
    const bool binding = !call->alias && !std::strcmp(operation, "bind_address");
    if (!closure && !binding) {
        *error = MLVM_K_UNIMPLEMENTED;
        return nullptr;
    }
    const auto *id = string_member(source, "resource_id");
    const auto *capability = string_member(source, closure ? "callback_id" : "library_id");
    const auto *symbol = string_member(source, "symbol");
    const auto *version_value = mlvm_k_get(source, "version");
    const auto *version = version_value ? string_member(source, "version") : nullptr;
    if (!id || !capability || (binding && (!symbol || (version_value && !version)))) {
        *error = "missing or invalid FFI capability request";
        return nullptr;
    }
    if (call->context->named_resources.size() >= 4096) {
        *error = "FFI context resource limit reached";
        return nullptr;
    }
    try {
        auto [slot, inserted] = call->context->named_resources.emplace(id, mlvm_ffi_context::Resource{});
        if (!inserted) {
            *error = "FFI resource id already in use";
            return nullptr;
        }
        mlvm_ffi_status result;
        if (closure)
            result = mlvm_ffi_closure_create(call->context, capability, &slot->second.closure);
        else
            result = mlvm_ffi_bind_symbol(call->context, capability, symbol, version, &slot->second.binding);
        if (result != MLVM_FFI_OK) {
            call->context->named_resources.erase(slot);
            *error = result == MLVM_FFI_UNSUPPORTED ? MLVM_K_UNIMPLEMENTED :
                     mlvm_ffi_status_string(result);
            return nullptr;
        }
        try {
            call->created = id;
        } catch (...) {
            mlvm_ffi_resource_release(call->context, id);
            throw;
        }
        auto *value = mlvm_k_new(MLVM_K_OBJECT);
        if (!value || !mlvm_k_put(value, "resource_id", mlvm_k_string(id))) {
            mlvm_k_free(value);
            mlvm_ffi_resource_release(call->context, id);
            return nullptr;
        }
        if (call->alias) {
            auto *forwarded = mlvm_k_new(MLVM_K_OBJECT);
            if (!forwarded ||
                !mlvm_k_put(forwarded, "routed_kernel", mlvm_k_string("domainlet.langsys.ffi.callback_bridge")) ||
                !mlvm_k_put(forwarded, "routed_operation", mlvm_k_string("emit_trampoline")) ||
                !mlvm_k_put(forwarded, "status", mlvm_k_string("ok")) ||
                !mlvm_k_put(forwarded, "diagnostics", mlvm_k_new(MLVM_K_ARRAY)) ||
                !mlvm_k_object_set(forwarded, "value", value)) {
                mlvm_k_free(value);
                mlvm_k_free(forwarded);
                mlvm_ffi_resource_release(call->context, id);
                return nullptr;
            }
            return forwarded;
        }
        return value;
    } catch (const std::bad_alloc &) { return nullptr; }
    catch (...) {
        *error = "native FFI provider failed";
        return nullptr;
    }
}

} // namespace

extern "C" mlvm_k_value *mlvm_ffi_run(mlvm_ffi_context *context, const char *name,
                                       const mlvm_k_value *payload, const mlvm_k_value *options)
{
    if (!context || !name)
        return nullptr;
    if (context->in_hook)
        return nullptr;
    if (!std::strncmp(name, "domainlet.", 10))
        name += 10;
    const bool alias = !std::strcmp(name, "ilkern.ffi");
    if (!alias && std::strcmp(name, "langsys.ffi.native_symbol") &&
        std::strcmp(name, "langsys.ffi.callback_bridge") &&
        std::strcmp(name, "langsys.ffi.closure_conversion") &&
        std::strcmp(name, "langsys.ffi.foreign_exception"))
        return nullptr;
    const auto *entry = mlvm_catalog_find(name);
    if (!entry)
        return nullptr;
    mlvm_kernel kernel{};
    mlvm_k_value *metadata = nullptr;
    NativeCall call{context, alias, name, {}, {}};
    if (!mlvm_catalog_kernel(entry, native_catalog_execute, &call, &kernel, &metadata))
        return nullptr;
    auto *result = mlvm_kernel_run(&kernel, payload, options);
    mlvm_k_free(metadata);
    if (!result && !call.created.empty())
        mlvm_ffi_resource_release(context, call.created.c_str());
    if (!result && !call.pending_frame.empty())
        mlvm_ffi_resource_release(context, call.pending_frame.c_str());
    return result;
}

extern "C" void *mlvm_ffi_resource_address(mlvm_ffi_context *context, const char *id)
{
    if (!context || !id)
        return nullptr;
    if (context->in_hook)
        return nullptr;
    const auto found = context->named_resources.find(id);
    if (found == context->named_resources.end() || found->second.retired)
        return nullptr;
    if (found->second.captured_entry)
        return found->second.captured_entry->entry;
    if (found->second.unwind_pad)
        return found->second.unwind_pad->profile->entry;
    return found->second.closure ? mlvm_ffi_closure_entry(found->second.closure) :
                                   mlvm_ffi_binding_address(found->second.binding);
}

extern "C" mlvm_ffi_status mlvm_ffi_resource_release(mlvm_ffi_context *context, const char *id)
{
    if (!context || !id)
        return MLVM_FFI_INVALID;
    if (context->in_hook) return MLVM_FFI_BUSY;
    const auto found = context->named_resources.find(id);
    if (found == context->named_resources.end() || found->second.retired)
        return MLVM_FFI_NOT_FOUND;
    if (found->second.frame) {
        if (found->second.frame->thread != std::this_thread::get_id())
            return MLVM_FFI_BUSY;
        return leave_frame(context, found->second, false);
    }
    if (found->second.unwind_profile) {
        if (found->second.unwind_profile->pads)
            return MLVM_FFI_BUSY;
        found->second.unwind_profile.reset();
        found->second.retired = true;
        --context->resources;
        return MLVM_FFI_OK;
    }
    if (found->second.unwind_pad) {
        --found->second.unwind_pad->profile->pads;
        found->second.unwind_pad.reset();
        found->second.retired = true;
        --context->resources;
        return MLVM_FFI_OK;
    }
    if (found->second.environment) {
        if (found->second.environment->entries)
            return MLVM_FFI_BUSY;
        found->second.environment.reset();
        found->second.retired = true;
        --context->resources;
        return MLVM_FFI_OK;
    }
    if (found->second.captured_entry) {
        auto &entry = *found->second.captured_entry;
        dinv_closure_destroy(entry.closure);
        --entry.environment->entries;
        found->second.captured_entry.reset();
        found->second.retired = true;
        --context->resources;
        return MLVM_FFI_OK;
    }
    mlvm_ffi_closure_destroy(found->second.closure);
    mlvm_ffi_binding_destroy(found->second.binding);
    found->second.closure = nullptr;
    found->second.binding = nullptr;
    found->second.retired = true;
    return MLVM_FFI_OK;
}
