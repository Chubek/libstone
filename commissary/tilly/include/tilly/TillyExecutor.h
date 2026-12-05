/*
 * TillyExecutor.h - the engine boundary.
 *
 * The executor composes the other SDK objects into one run:
 *
 *   forms  ->  loader aliases  ->  directive registry  ->  host library
 *          ->  environ scopes  ->  diagnostics / output
 *
 * It owns the host runtime (currently CCAMR/Lua) but exposes no host types.
 * The host evaluates the rewritten engine, which in turn presents every Tilly
 * form to `tilly_executor_dispatch()`.  In other words the executor does not
 * contain language semantics; it contains the call protocol.
 */
#ifndef TILLY_EXECUTOR_H
#define TILLY_EXECUTOR_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"
#include "TillyDirective.h"
#include "TillyEnviron.h"
#include "TillyFrontend.h"
#include "TillyIntrin.h"
#include "TillyLoader.h"

#ifdef __cplusplus
extern "C" {
#endif

struct tilly_kernel_registry;
typedef struct tilly_kernel_registry tilly_kernel_registry_t;

typedef enum tilly_executor_mode {
    TILLY_MODE_CHECK = 0,  /* resolve and validate; do not run host effects */
    TILLY_MODE_INSPECT = 1,/* resolve declarations and print their interface */
    TILLY_MODE_RUN = 2,    /* evaluate top-level statements and the procedure */
    TILLY_MODE_DAEMON = 3  /* run a site in the background */
} tilly_executor_mode_t;

typedef tilly_status_t (*tilly_output_fn)(void *user, tilly_string_t chunk);

typedef struct tilly_output_sink {
    size_t struct_size;
    tilly_output_fn write;
    void *user;
} tilly_output_sink_t;

typedef struct tilly_executor_config {
    size_t struct_size;
    tilly_diagnostics_t *diagnostics;      /* borrowed, may be NULL */
    tilly_loader_t *loader;                /* borrowed, may be NULL */
    tilly_directive_t *directives;         /* borrowed, may be NULL */
    tilly_intrin_t *intrinsics;            /* borrowed, may be NULL */
    tilly_kernel_registry_t *kernels;      /* borrowed, may be NULL */
    tilly_string_t engine;                 /* rewritten engine source (Lua) */
    tilly_string_t library_bundle;         /* generated `modules[...]` chunk */
    tilly_string_t manifest_json;          /* validated manifest, may be empty */
    tilly_string_t preludes;               /* comma-separated prelude names */
    const tilly_output_sink_t *output;     /* borrowed; NULL collects */
    void *host;                            /* embedder context */
    /* Budgets.  Zero selects the documented default. */
    size_t max_forms;
    size_t max_call_depth;
    size_t max_output_bytes;
    size_t max_value_bytes;
} tilly_executor_config_t;

typedef struct tilly_run_options {
    size_t struct_size;
    tilly_executor_mode_t mode;
    const char *procedure;      /* NULL when no procedure was selected */
    const char *const *inputs;  /* procedure inputs, may be NULL */
    size_t input_count;
    const char *daemon_log;     /* TILLY_MODE_DAEMON only */
} tilly_run_options_t;

typedef struct tilly_executor tilly_executor_t;

tilly_executor_t *tilly_executor_create(const tilly_executor_config_t *config);
void tilly_executor_destroy(tilly_executor_t *executor);

tilly_diagnostics_t *tilly_executor_diagnostics(const tilly_executor_t *executor);
tilly_environ_t *tilly_executor_globals(tilly_executor_t *executor);
tilly_directive_t *tilly_executor_directives(const tilly_executor_t *executor);
tilly_intrin_t *tilly_executor_intrinsics(const tilly_executor_t *executor);
tilly_loader_t *tilly_executor_loader(const tilly_executor_t *executor);
tilly_kernel_registry_t *tilly_executor_kernels(const tilly_executor_t *executor);
void *tilly_executor_host(const tilly_executor_t *executor);
tilly_executor_mode_t tilly_executor_mode(const tilly_executor_t *executor);

/* Runs a parsed forest.  On TILLY_OK, tilly_executor_output() holds the
 * program's captured output and tilly_executor_exit_code() is zero. */
tilly_status_t tilly_executor_run(tilly_executor_t *executor,
                                  const tilly_forms_t *forms,
                                  const tilly_run_options_t *options);

/* Dispatches one resolved directive call.  The executor validates the call
 * against the descriptor, installs `call->env`, invokes the handler, and
 * enforces the output/value budgets. */
tilly_status_t tilly_executor_dispatch(tilly_executor_t *executor,
                                       const tilly_directive_desc_t *descriptor,
                                       tilly_call_t *call, tilly_value_t *out);

/* Appends to the captured output (or forwards to the sink). */
tilly_status_t tilly_executor_emit(tilly_executor_t *executor, tilly_string_t chunk);
tilly_string_t tilly_executor_output(const tilly_executor_t *executor);
void tilly_executor_clear_output(tilly_executor_t *executor);
int tilly_executor_exit_code(const tilly_executor_t *executor);
void tilly_executor_set_exit_code(tilly_executor_t *executor, int code);

/* Global convenience accessors. */
tilly_status_t tilly_executor_get_global(const tilly_executor_t *executor,
                                         const char *name, tilly_value_t *out);
tilly_status_t tilly_executor_set_global(tilly_executor_t *executor,
                                         const char *name, const tilly_value_t *value);

/* Counters for tests and telemetry. */
size_t tilly_executor_form_count(const tilly_executor_t *executor);
size_t tilly_executor_call_count(const tilly_executor_t *executor);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_EXECUTOR_H */
