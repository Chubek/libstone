/*
 * TillySDK.h - the aggregate embedding interface.
 *
 * Tilly is not a general-purpose language with its own evaluator.  A Tilly
 * source file is a declaration plus a sequence of library calls, and the SDK
 * exists to make those calls first-class for an embedding application:
 *
 *     frontend  -> immutable form forest
 *     loader    -> bundled library catalogue and import aliases
 *     directives-> the callable surface (one descriptor per Ns:Op)
 *     environ   -> named scopes for procedure frames
 *     intrinsics-> native callables behind directives
 *     kernels   -> millstone kernels bound through Cephyr
 *     ffi       -> explicit foreign-library access
 *     executor  -> the run loop and budgets
 *
 * Create one tilly_sdk_t, run a program, then destroy it.  Every subsystem
 * is also usable on its own; the aggregate only wires the defaults.
 */
#ifndef TILLY_SDK_H
#define TILLY_SDK_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"
#include "TillyDirective.h"
#include "TillyEnviron.h"
#include "TillyExecutor.h"
#include "TillyFFI.h"
#include "TillyFrontend.h"
#include "TillyIntrin.h"
#include "TillyKernel.h"
#include "TillyLoader.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tilly_sdk_config {
    size_t struct_size;
    /* Optional borrowed diagnostics object.  When NULL the SDK creates one. */
    tilly_diagnostics_t *diagnostics;
    /* Comma-separated preludes; NULL keeps the build default. */
    const char *preludes;
    /* Generated module bundle (`modules[...] = ...`); NULL uses the bundle
     * the runtime was built with. */
    const char *library_bundle;
    size_t library_bundle_size;
    /* Rewritten engine source; NULL uses the built-in engine. */
    const char *engine;
    size_t engine_size;
    /* Optional kernel shim produced by the Cephyr binding step. */
    const char *kernel_library;
    const char *kernel_catalogue;
    /* Optional validated manifest JSON. */
    const char *manifest_json;
    /* Output sink; NULL collects internally. */
    const tilly_output_sink_t *output;
    void *host;
    uint32_t flags;
    /* Comma-separated domainlet directories; NULL reads TILLY_DOMAINLET_PATH.
     * Appended for ABI stability. */
    const char *domainlet_path;
} tilly_sdk_config_t;

typedef enum tilly_sdk_flags {
    TILLY_SDK_DEFAULT = 0,
    TILLY_SDK_OWN_DIAGNOSTICS = 1 << 0,
    TILLY_SDK_BIND_STANDARD_INTRINSICS = 1 << 1,
    TILLY_SDK_BIND_KERNELS = 1 << 2
} tilly_sdk_flags_t;

typedef struct tilly_sdk {
    size_t struct_size;
    uint32_t abi_version;
    tilly_diagnostics_t *diagnostics;
    tilly_loader_t *loader;
    tilly_directive_t *directives;
    tilly_intrin_t *intrinsics;
    tilly_kernel_registry_t *kernels;
    tilly_frontend_t *frontend;
    tilly_executor_t *executor;
    void *host;
    uint32_t flags;
} tilly_sdk_t;

const char *tilly_sdk_version_string(void);
uint32_t tilly_sdk_abi_version(void);

/* Creates an SDK.  Diagnostics is created when `config->diagnostics` is NULL;
 * every other subsystem is created unconditionally.  Returns NULL and writes
 * a diagnostic into the supplied object when allocation fails. */
tilly_sdk_t *tilly_sdk_create(const tilly_sdk_config_t *config);
void tilly_sdk_destroy(tilly_sdk_t *sdk);

/* Convenience: parse and run `source` in one call.  Equivalent to the explicit
 * frontend + executor sequence. */
tilly_status_t tilly_sdk_run_source(tilly_sdk_t *sdk, tilly_string_t source,
                                    const char *source_name,
                                    const tilly_run_options_t *options);
tilly_status_t tilly_sdk_run_file(tilly_sdk_t *sdk, const char *path,
                                  const tilly_run_options_t *options);

tilly_string_t tilly_sdk_output(const tilly_sdk_t *sdk);
int tilly_sdk_failed(const tilly_sdk_t *sdk);

/* Renders diagnostics, or an empty string when none were recorded. */
tilly_status_t tilly_sdk_render_diagnostics(const tilly_sdk_t *sdk,
                                            tilly_owned_string_t *out);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_SDK_H */
