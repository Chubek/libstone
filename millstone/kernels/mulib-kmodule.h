/* Extract a module name from .ko or compressed .ko filename.
 * See manual/mulib-kmodule.md. C11, caller-owned buffers.
 */
#ifndef MULIB_KMODULE_H
#define MULIB_KMODULE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_kmodule(const char *path,mulib_distro_view *name) {
if(!path||!name)return 0;const char *b=strrchr(path,'/');b=b?b+1:path;const char *k=strstr(b,".ko");if(!k||k==b||(* (k+3)&&strcmp(k+3,".xz")&&strcmp(k+3,".zst")&&strcmp(k+3,".gz")))return 0;name->p=(const unsigned char*)b;name->n=(size_t)(k-b);return 1;
}
#ifdef __cplusplus
}
#endif
#endif
