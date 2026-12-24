#ifndef SEQUENTIR_INTEROP_H
#define SEQUENTIR_INTEROP_H

#include "sequentir/embed.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t seq_ffi_type;
enum {
    SEQ_FFI_U32 = 1,   /* IR u32, native uint32_t */
    SEQ_FFI_BOOL = 2   /* IR bool, native uint8_t constrained to 0 or 1 */
};

/* Bind an actual shared-library function using the platform's default C ABI.
 * The symbol and signature must match the declaration at every IR call.
 * The caller is responsible for matching the actual native prototype. The
 * signature is copied; the library stays loaded until the context is destroyed. */
int seq_bind_native_foreign(seq_context *, const char *external_name, const char *path,
                            const char *symbol, seq_ffi_type result,
                            const seq_ffi_type *arguments, size_t argument_count);

#ifdef __cplusplus
}
#endif
#endif
