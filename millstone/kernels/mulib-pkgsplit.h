/* Classify staged file paths into runtime, development or debug packages.
 * See manual/mulib-pkgsplit.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGSPLIT_H
#define MULIB_PKGSPLIT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgsplit(const char *path) {
if(!mulib_distro_relpath(path))return 0;size_t n=strlen(path);if(!strncmp(path,"usr/lib/debug/",14)||(n>=6&&!strcmp(path+n-6,".debug")))return 3;if(!strncmp(path,"usr/include/",12)||(n>=2&&!strcmp(path+n-2,".a"))||(n>=3&&!strcmp(path+n-3,".pc")))return 2;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
