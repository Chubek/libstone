/*
 * TillyIntrin.h - native callables bound into the Tilly runtime.
 *
 * Intrinsics are the bridge between a directive handler and the host.  They
 * are deliberately separate from directives: a directive is a language-level
 * callable (`Proc:Define`) while an intrinsic is a native operation
 * (`file_read`, `peg_compile`, `markup_html`) that directives or the library
 * runtime invoke.
 *
 * The registry is process-local and owns only its descriptors.  Function
 * pointers and user data are borrowed and must outlive the registry.
 */
#ifndef TILLY_INTRIN_H
#define TILLY_INTRIN_H

#include "TillyCore.h"
#include "TillyDiagnostics.h"

#ifdef __cplusplus
extern "C" {
#endif

struct tilly_executor;
typedef struct tilly_executor tilly_executor_t;

typedef enum tilly_intrin_flags {
    TILLY_INTRIN_DEFAULT = 0,
    TILLY_INTRIN_PURE = 1 << 0,      /* no observable effect */
    TILLY_INTRIN_HOST = 1 << 1,      /* may touch the operating system */
    TILLY_INTRIN_BLOCKING = 1 << 2,  /* may block for I/O */
    TILLY_INTRIN_TRUSTED = 1 << 3,   /* native code; not sandboxed by the SDK */
    TILLY_INTRIN_KERNEL = 1 << 4     /* supplied by a millstone kernel binding */
} tilly_intrin_flags_t;

typedef tilly_status_t (*tilly_intrin_fn)(tilly_executor_t *executor,
                                          const tilly_value_t *args, size_t argc,
                                          tilly_value_t *out, void *user);

typedef struct tilly_intrin_desc {
    size_t struct_size;
    tilly_string_t name;      /* fully qualified, e.g. "std.file.read" */
    tilly_string_t signature; /* human-readable, e.g. "(string, string) -> string" */
    size_t min_args;
    size_t max_args;          /* SIZE_MAX for variadic */
    uint32_t flags;
    tilly_intrin_fn invoke;
    void *user;
} tilly_intrin_desc_t;

typedef struct tilly_intrin tilly_intrin_t;

tilly_intrin_t *tilly_intrin_registry_create(tilly_diagnostics_t *diagnostics);
void tilly_intrin_registry_destroy(tilly_intrin_t *registry);

tilly_status_t tilly_intrin_register(tilly_intrin_t *registry,
                                     const tilly_intrin_desc_t *descriptor);
tilly_status_t tilly_intrin_register_all(tilly_intrin_t *registry,
                                         const tilly_intrin_desc_t *descriptors,
                                         size_t count);
tilly_status_t tilly_intrin_unregister(tilly_intrin_t *registry, tilly_string_t name);
const tilly_intrin_desc_t *tilly_intrin_lookup(const tilly_intrin_t *registry,
                                               tilly_string_t name);
size_t tilly_intrin_count(const tilly_intrin_t *registry);
const tilly_intrin_desc_t *tilly_intrin_at(const tilly_intrin_t *registry, size_t index);

/* Invokes a registered intrinsic after checking arity.  `out` must be zeroed
 * or previously destroyed. */
tilly_status_t tilly_intrin_invoke(tilly_executor_t *executor,
                                   const tilly_intrin_t *registry,
                                   tilly_string_t name, const tilly_value_t *args,
                                   size_t argc, tilly_value_t *out);

/* Resolves a symbol from a shared library and wraps it in an intrinsic.  The
 * function must have the tilly_intrin_fn signature.  `library` is a handle
 * previously returned by tilly_ffi_open() and stays open for the lifetime of
 * the registration. */
tilly_status_t tilly_intrin_bind_symbol(tilly_intrin_t *registry, void *library,
                                        tilly_string_t name, tilly_string_t symbol,
                                        tilly_string_t signature, uint32_t flags,
                                        tilly_diagnostics_t *diagnostics);

#ifdef __cplusplus
}
#endif

#endif /* TILLY_INTRIN_H */
