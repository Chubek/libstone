#ifndef FIRESTONE_PROOF_C_H
#define FIRESTONE_PROOF_C_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef enum fsproof_status {
    FSPROOF_CHECKED=0, FSPROOF_AXIOM_DEPENDENT=1, FSPROOF_COUNTEREXAMPLE=2,
    FSPROOF_UNKNOWN=3, FSPROOF_INCOMPLETE=4, FSPROOF_RESOURCE_LIMIT=5, FSPROOF_ERROR=6
} fsproof_status;
typedef struct fsproof_result fsproof_result;
typedef struct fsproof_limits {
    size_t steps, nodes, bytes, depth, bits, assignments;
} fsproof_limits;
fsproof_limits fsproof_default_limits(void);
/* Input buffers are borrowed for the call only, and must be non-NULL even when
 * empty; sizes are in bytes and do not include a terminator. The optional
 * caller-owned axiom array contains axiom_count pointers to NUL-terminated
 * names (each at most 256 bytes); the array itself need not be terminated.
 * A NULL result denotes allocation failure. Strings returned by accessors are
 * owned by the result and valid until fsproof_free. The result is immutable.
 * A NULL result is accepted by all accessors and fsproof_free: status returns
 * FSPROOF_RESOURCE_LIMIT, message returns "allocation failure", admission and
 * axiom count return zero, and judgment and axiom return NULL.
 * Passing an invalid/freed handle is undefined as with any native C API.
 */
fsproof_result* fsproof_check(const char* theory,size_t theory_size,const char* certificate,size_t certificate_size,
                             const char* const* allowed_axioms,size_t axiom_count,int allow_classical,const fsproof_limits* limits);
fsproof_result* fsproof_check_dtt(const char* certificate,size_t size,const fsproof_limits* limits);
fsproof_status fsproof_result_status(const fsproof_result* result);
int fsproof_result_admitted(const fsproof_result* result);
const char* fsproof_message(const fsproof_result* result);
const char* fsproof_judgment(const fsproof_result* result);
size_t fsproof_axiom_count(const fsproof_result* result);
const char* fsproof_axiom(const fsproof_result* result,size_t index);
void fsproof_free(fsproof_result* result);
#ifdef __cplusplus
}
#endif
#endif
