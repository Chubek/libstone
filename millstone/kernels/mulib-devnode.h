/* Validate a proposed char/block device node descriptor.
 * See manual/mulib-devnode.md. C11, caller-owned buffers.
 */
#ifndef MULIB_DEVNODE_H
#define MULIB_DEVNODE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_devnode(const char *path,uint32_t mode,uint32_t major,uint32_t minor) {
unsigned type=mode&0170000;return path&&mulib_distro_relpath(path)&&(!strncmp(path,"dev/",4))&&(type==0020000||type==0060000)&&major<=0xfff&&minor<=0xfffff&&!(mode&~0177777u);
}
#ifdef __cplusplus
}
#endif
#endif
