/* Find first license missing from a supplied license allowlist.
 * See manual/mulib-licenseaudit.md. C11, caller-owned buffers.
 */
#ifndef MULIB_LICENSEAUDIT_H
#define MULIB_LICENSEAUDIT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_licenseaudit(const char *const *licenses,size_t n,const char *const *allowed,size_t m,size_t *bad) {
if(!licenses||!allowed||!bad)return 0;for(size_t i=0;i<n;i++){size_t j=0;while(j<m&&strcmp(licenses[i],allowed[j]))j++;if(j==m){*bad=i;return 2;}}*bad=n;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
