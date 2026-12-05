/*
 * TillyFFI.h - foreign library and symbol access.
 *
 * The FFI is intentionally narrow.  It exposes handles and a call helper for
 * integer and pointer arguments only.  Floating point, aggregates, variadics,
 * callbacks, and C++ symbols are out of scope: a library that needs them
 * should publish a `tilly_intrin_fn` shim instead.
 *
 * This interface is trusted.  Loading a library runs its initializers with
 * the embedding process's privileges.  The SDK does not sandbox it.
 */
#ifndef TILLY_FFI_H
#define TILLY_FFI_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum tilly_ffi_open_flags {
    TILLY_FFI_LAZY = 0,
    TILLY_FFI_NOW = 1 << 0,
    TILLY_FFI_GLOBAL = 1 << 1,
    TILLY_FFI_LOCAL = 1 << 2
} tilly_ffi_open_flags_t;

typedef struct tilly_ffi_library tilly_ffi_library_t;

tilly_ffi_library_t *tilly_ffi_open(const char *path, uint32_t flags,
                                    tilly_diagnostics_t *diagnostics);
void tilly_ffi_close(tilly_ffi_library_t *library);
void *tilly_ffi_symbol(tilly_ffi_library_t *library, const char *name);
/* A process-wide lookup for symbols already linked into the embedding
 * executable or its dependency closure. */
void *tilly_ffi_host_symbol(const char *name);
const char *tilly_ffi_path(const tilly_ffi_library_t *library);

typedef enum tilly_ffi_type {
    TILLY_FFI_VOID = 0,
    TILLY_FFI_INT = 1,
    TILLY_FFI_POINTER = 2,
    TILLY_FFI_CSTRING = 3
} tilly_ffi_type_t;

typedef struct tilly_ffi_arg {
    tilly_ffi_type_t type;
    union {
        int64_t integer;
        void *pointer;
        const char *cstring;
    } as;
} tilly_ffi_arg_t;

/* Calls `function` with up to eight arguments.  The return type is `result`
 * (which may be NULL for void).  CSTRING arguments are NUL terminated and
 * borrowed for the duration of the call.  This helper is best-effort: it does
 * not validate the callee's real prototype. */
tilly_status_t tilly_ffi_call(void *function, const tilly_ffi_arg_t *args,
                              size_t argc, tilly_ffi_arg_t *result);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_FFI_H */
