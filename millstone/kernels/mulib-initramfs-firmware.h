/* Select firmware names required by boot modules.
 * See manual/mulib-initramfs-firmware.md. C11, caller-owned buffers.
 */
#ifndef MULIB_INITRAMFS_FIRMWARE_H
#define MULIB_INITRAMFS_FIRMWARE_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_initramfs_firmware(const char *const *required,size_t n,const char *const *available,size_t m,size_t *out) {
if(!required||!available||!out)return 0;for(size_t i=0;i<n;i++){if(!mulib_distro_relpath(required[i]))return 0;size_t j=0;for(;j<m;j++)if(!strcmp(required[i],available[j]))break;if(j==m)return 0;out[i]=j;}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
