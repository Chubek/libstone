/* Parse decimal SOURCE_DATE_EPOCH into a uint64_t value.
 * See manual/mulib-sourceepoch.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SOURCEEPOCH_H
#define MULIB_SOURCEEPOCH_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_sourceepoch(const char *value,uint64_t *epoch) {
return value&&mulib_distro_u64(value,strlen(value),10,epoch);
}
#ifdef __cplusplus
}
#endif
#endif
