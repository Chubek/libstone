/* Evaluate requested build capabilities against an explicit allowlist.
 * See manual/mulib-buildsandbox.md. C11, caller-owned buffers.
 */
#ifndef MULIB_BUILDSANDBOX_H
#define MULIB_BUILDSANDBOX_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_buildsandbox(uint64_t requested,uint64_t allowed,uint64_t *denied) {
if(!denied)return 0;*denied=requested&~allowed;return *denied==0;
}
#ifdef __cplusplus
}
#endif
#endif
