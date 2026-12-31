/* Assign stable archive inode numbers to device/inode identities.
 * See manual/mulib-fshardlink.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSHARDLINK_H
#define MULIB_FSHARDLINK_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fshardlink(const uint64_t *dev,const uint64_t *ino,size_t n,uint32_t *id) {
if(!dev||!ino||!id||n>UINT32_MAX)return 0;
 for(size_t i=0;i<n;i++){id[i]=(uint32_t)i+1;for(size_t j=0;j<i;j++)if(dev[i]==dev[j]&&ino[i]==ino[j]){id[i]=id[j];break;}}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
