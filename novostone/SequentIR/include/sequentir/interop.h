#ifndef SEQUENTIR_INTEROP_H
#define SEQUENTIR_INTEROP_H

#include "sequentir/embed.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t seq_ffi_type;
enum {
    SEQ_FFI_U32 = 1,   /* IR u32, native uint32_t */
    SEQ_FFI_BOOL = 2,  /* IR bool, native uint8_t constrained to 0 or 1 */
    /* The following tags are available only in the typed host API. */
    SEQ_FFI_STRUCT = 3,
    SEQ_FFI_U8 = 4,
    SEQ_FFI_U64 = 5,
    SEQ_FFI_FLOAT = 6,  /* native float */
    SEQ_FFI_DOUBLE = 7, /* native double */
    SEQ_FFI_VOID = 8    /* result only */
};

/* Bind an actual shared-library function using the platform's default C ABI.
 * The symbol and signature must match the declaration at every IR call.
 * The caller is responsible for matching the actual native prototype. The
 * signature is copied; the library stays loaded until the context is destroyed. */
int seq_bind_native_foreign(seq_context *, const char *external_name, const char *path,
                            const char *symbol, seq_ffi_type result,
                            const seq_ffi_type *arguments, size_t argument_count);

typedef struct seq_ffi_struct seq_ffi_struct;

typedef struct seq_ffi_value_type {
    seq_ffi_type kind;
    const seq_ffi_struct *layout; /* required for STRUCT, NULL otherwise */
} seq_ffi_value_type;

typedef struct seq_ffi_field {
    size_t offset;             /* offsetof in the native C struct */
    seq_ffi_value_type type;
} seq_ffi_field;

struct seq_ffi_struct {
    size_t size;               /* sizeof the native C struct */
    size_t alignment;          /* alignof / _Alignof the native C struct */
    const seq_ffi_field *fields; /* in declaration order, excluding padding */
    size_t field_count;         /* must be nonzero */
};

typedef struct seq_ffi_argument {
    const void *data;
    size_t size;
} seq_ffi_argument;

/* Bind a fixed C signature for host calls. The complete signature is copied;
 * successful bindings keep the shared library loaded until context destruction.
 * The name shares the foreign binding namespace. Layouts are checked against
 * the default C ABI; the host must match the actual native prototype. */
int seq_bind_typed_native_foreign(seq_context *, const char *name, const char *path,
                                  const char *symbol, const seq_ffi_value_type *result,
                                  const seq_ffi_value_type *arguments, size_t argument_count);

/* Invoke a binding made by seq_bind_typed_native_foreign. All buffers contain
 * native object representations and must have the exact bound size, but do
 * not need to be aligned. Pass NULL and zero for a void result. Result bytes
 * are written only on success, with struct padding set to zero.
 * See seq_error on failure. */
int seq_call_typed_native_foreign(seq_context *, const char *name,
                                  const seq_ffi_argument *arguments, size_t argument_count,
                                  void *result, size_t result_size);

#ifdef __cplusplus
}
#endif
#endif
