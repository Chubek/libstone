/* Select exactly one payload entry for each declared hard-link group.
 * See manual/mulib-cpio-hardlink.md. C11, caller-owned buffers.
 */
#ifndef MULIB_CPIO_HARDLINK_H
#define MULIB_CPIO_HARDLINK_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_cpio_hardlink(const uint64_t *device,const uint64_t *ino,const uint32_t *size,size_t n,uint8_t *payload) {
if(!device||!ino||!size||!payload)return 0;
 for(size_t i=0;i<n;i++){payload[i]=1;for(size_t j=0;j<i;j++)if(device[i]==device[j]&&ino[i]==ino[j]){if(size[i]!=size[j])return 0;payload[i]=0;break;}}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
