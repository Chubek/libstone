/* Preflight CPIO extraction entries against lexical traversal and symlink ancestors.
 * See manual/mulib-cpio-extract.md. C11, caller-owned buffers.
 */
#ifndef MULIB_CPIO_EXTRACT_H
#define MULIB_CPIO_EXTRACT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_cpio_extract(const char *const *paths,const uint8_t *symlink,size_t n) {
if(!paths||!symlink)return 0;
 for(size_t i=0;i<n;i++){if(!mulib_distro_relpath(paths[i]))return 0;for(size_t j=0;j<n;j++)if(i!=j){size_t m=strlen(paths[j]);if(!strcmp(paths[i],paths[j])||(symlink[j]&&!strncmp(paths[i],paths[j],m)&&paths[i][m]=='/'))return 0;}}
 return 1;
}
#ifdef __cplusplus
}
#endif
#endif
