/* Match root=UUID or LABEL selectors to discovered device metadata.
 * See manual/mulib-rootdiscover.md. C11, caller-owned buffers.
 */
#ifndef MULIB_ROOTDISCOVER_H
#define MULIB_ROOTDISCOVER_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_rootdiscover(const char *selector,const char *const *paths,const char *const *uuid,const char *const *label,size_t n,size_t *out) {
if(!selector||!paths||!uuid||!label||!out)return 0;size_t k=n;for(size_t i=0;i<n;i++){int hit=!strncmp(selector,"UUID=",5)?uuid[i]&&!strcmp(selector+5,uuid[i]):!strncmp(selector,"LABEL=",6)?label[i]&&!strcmp(selector+6,label[i]):!strcmp(selector,paths[i]);if(hit){if(k!=n)return 0;k=i;}}if(k==n)return 0;*out=k;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
