#ifndef P8CODE_H
#define P8CODE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* ABI v1. Handles are immutable after successful load; destroy after all uses.
 * All diagnostic/storage buffers are caller-owned. No C++ exception escapes. */
#define P8CODE_ABI_VERSION 1u
typedef struct p8code_module p8code_module;
typedef enum p8code_status {
    P8CODE_OK=0, P8CODE_INVALID=1, P8CODE_TRAP=2, P8CODE_BUFFER=3,
    P8CODE_INTERNAL=4
} p8code_status;
/* Verify on load; on failure *out is NULL. Input bytes are copied/decoded. */
p8code_status p8code_load(const uint8_t*,size_t,p8code_module**,char*,size_t);
p8code_status p8code_assemble(const char*,size_t,p8code_module**,char*,size_t);
void p8code_destroy(p8code_module*);
/* Query binary length with NULL buffer. On too-small buffer, no bytes are written. */
p8code_status p8code_encode(const p8code_module*,uint8_t*,size_t*,char*,size_t);
/* Scalar-only embedding boundary, canonical bit patterns. No implicit pointer ABI.
 * On success writes the exact scalar result count; if output space is insufficient,
 * returns BUFFER without executing. On trap publishes no result or step count. */
p8code_status p8code_run(const p8code_module*,const uint64_t*,size_t,
                        uint64_t*,size_t*,uint64_t fuel,uint64_t*,char*,size_t);
#ifdef __cplusplus
}
#endif
#endif
