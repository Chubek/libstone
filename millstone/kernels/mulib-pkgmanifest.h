/* Verify path, expected digest and file size against an installed file record.
 * See manual/mulib-pkgmanifest.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGMANIFEST_H
#define MULIB_PKGMANIFEST_H
#include "detail/mulib-distro-core.h"
#include "mulib-fstree.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgmanifest(const mulib_fstree_node *entry,const char *path,uint64_t size,const unsigned char digest[32]) {
return entry&&path&&digest&&mulib_distro_relpath(path)&&!strcmp(entry->path,path)&&entry->size==size&&mulib_distro_digest_eq(entry->digest,digest);
}
#ifdef __cplusplus
}
#endif
#endif
