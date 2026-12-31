#ifndef MLVM_INTEROP_LIFETIMES_H
#define MLVM_INTEROP_LIFETIMES_H

#include "../kernel.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mlvm_interop_context mlvm_interop_context;
typedef struct mlvm_interop_task_control mlvm_interop_task_control;

typedef enum {
    MLVM_INTEROP_LIFETIME_OK = 0,
    MLVM_INTEROP_LIFETIME_INVALID,
    MLVM_INTEROP_LIFETIME_DUPLICATE,
    MLVM_INTEROP_LIFETIME_NOT_PENDING,
    MLVM_INTEROP_LIFETIME_FAILURE
} mlvm_interop_lifetime_status;

/* A host owns the context and protects destruction against concurrent callers.
 * The limit bounds retained futures and the task mailbox (1–65536). Context
 * destruction requests cooperative cancellation and joins its worker; it is
 * invalid inside a callback using the context. No global context is created. */
mlvm_interop_context *mlvm_interop_context_create(size_t future_limit);
mlvm_interop_lifetime_status mlvm_interop_context_destroy(mlvm_interop_context *);

/* A registered task runs on the context's Plaid mailbox worker. The input and
 * cancellation control are borrowed for the call. A zero return publishes the
 * owned result (NULL means null); a nonzero return rejects with an owned
 * {code,message} object or a generic failure. MLVM frees either result.
 * The host keeps user_data live until context destruction. */
typedef int (*mlvm_interop_task)(void *user_data, const mlvm_k_value *input,
                                const mlvm_interop_task_control *, mlvm_k_value **result);
int mlvm_interop_task_cancelled(const mlvm_interop_task_control *);
mlvm_interop_lifetime_status mlvm_interop_register_task(mlvm_interop_context *,
                                                        const char *name,
                                                        mlvm_interop_task, void *user_data);

/* A foreign producer can complete a host-created pending promise, once.
 * Handles are owned MLVM record values. Pass them as payload.future to
 * adapt_future, propagate_cancel, or propagate_error. Only a host-created
 * promise can be resolved through this API. Repeating propagation to the same
 * terminal state is a no-op; other terminal transitions are errors. Cancelling
 * running work signals the control but does not stop or roll back the callback.
 * Terminal handles can be explicitly forgotten; later use is rejected. */
mlvm_k_value *mlvm_interop_make_promise(mlvm_interop_context *);
mlvm_interop_lifetime_status mlvm_interop_resolve_promise(mlvm_interop_context *,
                                    const mlvm_k_value *future, const mlvm_k_value *value);
mlvm_interop_lifetime_status mlvm_interop_forget_future(mlvm_interop_context *,
                                                        const mlvm_k_value *future);

/* Run async_bridge or plugin_boundary as a regular catalog kernel using an
 * explicit context. A NULL context permits only pure capability negotiation.
 * Schedule uses {task, input?}; adapt uses {future, wait_ms?} (0–60000 ms).
 * A mailbox callback cannot wait for an unfinished future on its own loop. */
mlvm_k_value *mlvm_interop_run(mlvm_interop_context *, const char *kernel,
                               const mlvm_k_value *payload, const mlvm_k_value *options);

/* Native host-only permission and callable entrypoint APIs. Authorization
 * is only for a trusted absolute library path and its trusted dependency
 * environment. Authorization does not load it. Both manifests use
 * abi="sequentir-extension-v1", versions, features and requires; the plugin
 * manifest additionally requires name and a list of qualified entrypoints.
 * Call load_plugin with {name}, bind_entrypoints with {plugin, entrypoints?},
 * and unload_plugin with {plugin}. A plugin's isolated SequentIR context has
 * its ordinary stdlib for plugin code; external invocation is limited to
 * declared, bound entrypoints. Binding records are context-local names,
 * not native addresses; they are invalidated when their plugin unloads.
 * Authorization and invocation return owned {status,value,diagnostics}.
 * Invocation uses SequentIR's input string and returns {bytes:[0..255]}.
 * Without the optional native provider, these operations report unavailable. */
mlvm_k_value *mlvm_interop_authorize_plugin(mlvm_interop_context *, const char *absolute_path,
                    const mlvm_k_value *host_abi, const mlvm_k_value *plugin_manifest);
mlvm_k_value *mlvm_interop_invoke_plugin(mlvm_interop_context *,
                                         const mlvm_k_value *binding, const char *input);

#ifdef __cplusplus
}
#endif

#endif
