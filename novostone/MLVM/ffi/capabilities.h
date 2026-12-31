#ifndef MLVM_FFI_CAPABILITIES_H
#define MLVM_FFI_CAPABILITIES_H

#include "../kernel.h"
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mlvm_ffi_context mlvm_ffi_context;
typedef struct mlvm_ffi_binding mlvm_ffi_binding;
typedef struct mlvm_ffi_closure mlvm_ffi_closure;

typedef enum mlvm_ffi_status {
    MLVM_FFI_OK, MLVM_FFI_INVALID, MLVM_FFI_UNSUPPORTED, MLVM_FFI_NOT_FOUND,
    MLVM_FFI_BUSY, MLVM_FFI_PROVIDER_ERROR, MLVM_FFI_NO_MEMORY
} mlvm_ffi_status;

/* Callbacks are invoked synchronously on the calling thread. They must not
   throw or unwind through the C ABI. ret and args have the declared C types. */
typedef void (*mlvm_ffi_host_callback)(void *user, void *ret, void **args);
typedef void (*mlvm_ffi_user_destructor)(void *user);

/* Runtime hooks run synchronously on the entering thread, must not throw, and
   must not reenter this context. On successful enter the runtime owns cookie
   until exactly one leave; failed enter must not leave a live attachment.
   invoke borrows an MLVM array, returns an owned MLVM value through *result
   only on success, and returns NULL on failure. leave receives success=0 when
   invocation or result validation fails. A failed leave still terminates the
   host attachment. The runtime registration and user data remain caller-owned.
   Value kinds are "null", "bool", "integer", "number", "string". */
typedef mlvm_ffi_status (*mlvm_ffi_runtime_enter)(void *user, void **cookie);
typedef mlvm_ffi_status (*mlvm_ffi_runtime_invoke)(
    void *user, void *cookie, const mlvm_k_value *arguments, mlvm_k_value **result);
typedef mlvm_ffi_status (*mlvm_ffi_runtime_leave)(void *user, void *cookie, int success);
mlvm_ffi_status mlvm_ffi_context_register_runtime(
    mlvm_ffi_context *context, const char *id, const char *result_kind,
    size_t argument_count, const char *const *argument_kinds, void *user,
    mlvm_ffi_runtime_enter enter, mlvm_ffi_runtime_invoke invoke, mlvm_ffi_runtime_leave leave);

/* Captured closure callbacks run synchronously and cannot unwind. The capture
   byte span and receiver are borrowed for this call only. A receiver is a
   host-registered borrowed pointer with an exact caller-provided type name.
   The host must keep code, user state and receivers alive until all entries
   using them are quiescent and released. */
typedef void (*mlvm_ffi_captured_callback)(
    void *user, const void *capture, size_t capture_size, void *receiver, void *ret, void **args);
mlvm_ffi_status mlvm_ffi_context_register_captured_callback(
    mlvm_ffi_context *context, const char *id, const char *result_type,
    size_t argument_count, const char *const *argument_types, const char *receiver_type,
    mlvm_ffi_captured_callback callback, void *user);
mlvm_ffi_status mlvm_ffi_context_register_receiver(
    mlvm_ffi_context *context, const char *id, const char *type_name, void *receiver);

/* A context borrows callback functions, user pointers, and dynamic-library
   handles registered below. The caller must keep these capabilities alive.
   Names, signatures, and type descriptions are copied into the context.
   Operations on one context must be externally serialized.
   Context destruction fails while any closure or binding is live. */
mlvm_ffi_context *mlvm_ffi_context_create(void);
mlvm_ffi_status mlvm_ffi_context_destroy(mlvm_ffi_context *context);

/* provider_library is a live tdyn_library_t*. It remains caller-owned and
   must outlive the context and every binding created from it. */
mlvm_ffi_status mlvm_ffi_context_register_library(
    mlvm_ffi_context *context, const char *id, void *provider_library);

/* C scalar names: void (return only), bool, i8/u8/i16/u16/i32/u32/i64/u64,
   f32, f64, ptr. The callback and user storage are borrowed. If destroy_user
   is non-NULL, ownership transfers only after successful registration; it is
   called exactly once when the context is destroyed, and must not throw. */
mlvm_ffi_status mlvm_ffi_context_register_callback(
    mlvm_ffi_context *context, const char *id, const char *result_type,
    size_t argument_count, const char *const *argument_types,
    mlvm_ffi_host_callback callback, void *user, mlvm_ffi_user_destructor destroy_user);

/* A binding retains the context registration, but not the caller's library.
   Its address remains valid only until either the binding or library is closed.
   The caller is responsible for matching the actual native prototype.
   The void destroy helpers ignore prohibited reentrant calls from a context
   hook; release the resource after the hook has returned. */
mlvm_ffi_status mlvm_ffi_bind_symbol(mlvm_ffi_context *context, const char *library_id,
                                    const char *symbol, const char *version,
                                    mlvm_ffi_binding **out);
void *mlvm_ffi_binding_address(const mlvm_ffi_binding *binding);
void mlvm_ffi_binding_destroy(mlvm_ffi_binding *binding);

/* Executable closure entry is borrowed from closure and valid until destroy.
   Before destroying, the caller must stop and join every invocation, and
   retire all published function pointers. Callback code must remain loaded.
   The provider owns a copy of the signature, including after CIF destruction. */
mlvm_ffi_status mlvm_ffi_closure_create(mlvm_ffi_context *context, const char *callback_id,
                                       mlvm_ffi_closure **out);
void *mlvm_ffi_closure_entry(const mlvm_ffi_closure *closure);
void mlvm_ffi_closure_destroy(mlvm_ffi_closure *closure);

/* Use the catalog envelope with an explicit caller-owned capability context.
   The supported operations include langsys.ffi.native_symbol/bind_address,
   langsys.ffi.callback_bridge and langsys.ffi.closure_conversion operations,
   the loader-owned Itanium foreign-exception profile when built for it, and
   ilkern.ffi/bridge_callback. See ffi/CAPABILITIES.md for each payload.
   payload data contains a caller-chosen nonempty resource_id; bindings also
   require library_id and symbol (optional version), closures callback_id.
   A successful result contains resource_id only, never a native address.
   Retrieve and release it through the typed accessors below. */
mlvm_k_value *mlvm_ffi_run(mlvm_ffi_context *context, const char *name,
                           const mlvm_k_value *payload, const mlvm_k_value *options);
void *mlvm_ffi_resource_address(mlvm_ffi_context *context, const char *resource_id);
mlvm_ffi_status mlvm_ffi_resource_release(mlvm_ffi_context *context, const char *resource_id);

const char *mlvm_ffi_status_string(mlvm_ffi_status status);

#ifdef __cplusplus
}
#endif
#endif
