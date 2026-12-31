/* Validate a root switch plan and produce a shell-free argv for switch_root.
 * See manual/mulib-switchroot.md. C11, caller-owned buffers.
 */
#ifndef MULIB_SWITCHROOT_H
#define MULIB_SWITCHROOT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_switchroot(const char *newroot,const char *init,const char **argv,size_t cap) {
if(!newroot||newroot[0]!='/'||!newroot[1]||!init||init[0]!='/'||!mulib_distro_relpath(newroot+1)||!mulib_distro_relpath(init+1)||!argv||cap<4)return 0;argv[0]="switch_root";argv[1]=newroot;argv[2]=init;argv[3]=0;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
