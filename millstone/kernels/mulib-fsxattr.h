/* Check a bounded extended-attribute set for namespace and duplicate names.
 * See manual/mulib-fsxattr.md. C11, caller-owned buffers.
 */
#ifndef MULIB_FSXATTR_H
#define MULIB_FSXATTR_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_fsxattr(const char *const *names,const size_t *lengths,size_t n,size_t max_total) {
if(!names||!lengths)return 0;
 for(size_t i=0;i<n;i++){if(!names[i]||!strchr(names[i],'.')||strlen(names[i])>255||lengths[i]>max_total)return 0;max_total-=lengths[i];for(size_t j=0;j<i;j++)if(!strcmp(names[i],names[j]))return 0;}return 1;
}
#ifdef __cplusplus
}
#endif
#endif
