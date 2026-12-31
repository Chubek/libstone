/* Validate a single SPDX-style license identifier token.
 * See manual/mulib-spdx.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SPDX_H
#define MULIB_SPDX_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_spdx(const char *id) {
if(!id||!*id)return 0;for(const char *p=id;*p;p++)if(!isalnum((unsigned char)*p)&&!strchr(".-+",*p))return 0;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
