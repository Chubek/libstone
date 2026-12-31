/* Find a repository package by name and exact version.
 * See manual/mulib-repoindex.md. C11, caller-owned buffers.
 */
#ifndef MULIB_REPOINDEX_H
#define MULIB_REPOINDEX_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_repoindex(const char *const *names,const char *const *versions,size_t n,const char *name,const char *version,size_t *out) {
if(!names||!versions||!name||!version||!out)return 0;for(size_t i=0;i<n;i++)if(!strcmp(names[i],name)&&!strcmp(versions[i],version)){*out=i;return 1;}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
