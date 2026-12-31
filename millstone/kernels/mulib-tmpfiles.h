/* Validate a simple tmpfiles directory entry.
 * See manual/mulib-tmpfiles.md. C11, caller-owned buffers.
 */
#ifndef MULIB_TMPFILES_H
#define MULIB_TMPFILES_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_tmpfiles(const char *path,uint32_t mode) {
return path&&path[0]=='/'&&mulib_distro_relpath(path+1)&&mode<=07777;
}
#ifdef __cplusplus
}
#endif
#endif
