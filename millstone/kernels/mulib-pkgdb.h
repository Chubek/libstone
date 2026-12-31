/* Bounded installed-package record table with version replacement.
 * See manual/mulib-pkgdb.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGDB_H
#define MULIB_PKGDB_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,version;int installed;} mulib_pkgdb_entry;
static inline int mulib_pkgdb_set(mulib_pkgdb_entry *a,size_t *n,size_t cap,mulib_pkgdb_entry x){
 if(!a||!n||*n>cap||!x.id||!x.version)return 0;
 for(size_t i=0;i<*n;i++)if(a[i].id==x.id){a[i]=x;return 1;}if(*n==cap)return 0;a[(*n)++]=x;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
