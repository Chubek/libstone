/* Check distinct trusted signer IDs against threshold and version freshness.
 * See manual/mulib-repotrust.md. C11, caller-owned buffers.
 */
#ifndef MULIB_REPOTRUST_H
#define MULIB_REPOTRUST_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_repotrust(const uint64_t *trusted,size_t n,const uint64_t *verified,size_t m,size_t threshold,uint64_t version,uint64_t minimum) {
if(!trusted||!verified||!threshold||threshold>n||version<minimum)return 0;size_t count=0;for(size_t i=0;i<m;i++){int dup=0;for(size_t j=0;j<i;j++)dup|=verified[j]==verified[i];if(dup)continue;for(size_t j=0;j<n;j++)if(verified[i]&&verified[i]==trusted[j]){count++;break;}}return count>=threshold;
}
#ifdef __cplusplus
}
#endif
#endif
