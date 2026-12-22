/**
 * Context-local compile policy plugins for embedders.
 */
#ifndef CHOMSKY3_PLUGIN_H
#define CHOMSKY3_PLUGIN_H

#include "chomsky3/chomsky3.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CHOMSKY3_PLUGIN_ABI_VERSION 1u

/**
 * Inspect a compile request before parsing or JIT fallback. Return CHOMSKY3_OK
 * to continue, or an error to stop compilation and report that code to the
 * caller. pattern is a borrowed NUL-terminated string valid during the call.
 */
typedef chomsky3_error_t (*chomsky3_plugin_validate_compile_t)(
    void *user_data,
    const char *pattern,
    chomsky3_target_t target,
    chomsky3_flags_t flags
);

typedef struct chomsky3_plugin {
    size_t struct_size;  /* Set to sizeof the descriptor passed by the caller. */
    uint32_t abi_version; /* Set to CHOMSKY3_PLUGIN_ABI_VERSION. */
    const char *name;     /* Nonempty, case-sensitive name unique in the context. */
    chomsky3_plugin_validate_compile_t validate_compile; /* Required. */
    void *user_data;
    void (*destroy)(void *user_data); /* Optional; called once per registration. */
} chomsky3_plugin_t;

/**
 * Register a compile validator on ctx. Validators run synchronously in
 * registration order; the first error stops the chain. Registration affects
 * future chomsky3_compile calls with this context only. It does not affect
 * deserialization, existing patterns, or chomsky3_compile with a NULL context.
 *
 * This ABI version is independent of the library release version. A descriptor
 * must contain all version 1 fields. A larger descriptor with the same version
 * is accepted, with trailing fields ignored. An unknown version returns
 * CHOMSKY3_ERROR_IO_VERSION_MISMATCH. An undersized descriptor, missing required
 * field, NULL context or descriptor, or duplicate name returns
 * CHOMSKY3_ERROR_INVALID_ARGUMENT.
 *
 * On success the library copies the descriptor fields and name. The host can
 * discard both after registration. The host must keep user_data and callback
 * code valid until unregistration returns or ctx is freed. The optional destroy
 * callback is run on unregistration or context destruction, never on a failed
 * registration. Keep the context alive until any patterns using it are freed.
 *
 * The host must serialize operations that use a given context with registration,
 * unregistration and context destruction, and serialize compile calls on a
 * context with plugins. A callback must not free its context. Compiling,
 * registering or unregistering on that context from a callback returns
 * CHOMSKY3_ERROR_EXEC_INVALID_STATE (via the error output for compilation).
 * C++ callbacks must not let exceptions cross the C API.
 */
CHOMSKY3_API chomsky3_error_t chomsky3_context_register_plugin(
    chomsky3_context_t *ctx,
    const chomsky3_plugin_t *plugin
);

/**
 * Remove a plugin by name and run its optional destroy callback before
 * returning. A NULL context, NULL or empty name, or unknown name returns
 * CHOMSKY3_ERROR_INVALID_ARGUMENT.
 */
CHOMSKY3_API chomsky3_error_t chomsky3_context_unregister_plugin(
    chomsky3_context_t *ctx,
    const char *name
);

#ifdef __cplusplus
}
#endif

#endif /* CHOMSKY3_PLUGIN_H */
