/* Rollback operation monotonic state transition with explicit failure.
 * See manual/mulib-pkgrollback.md. C11, caller-owned buffers.
 */
#ifndef MULIB_PKGROLLBACK_H
#define MULIB_PKGROLLBACK_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_pkgrollback(unsigned *state,unsigned expected,unsigned next) {
if(!state||*state!=expected||expected>=3||next!=expected+1)return 0;*state=next;return 1;
}
#include "mulib-pkgtransaction.h"
/* Recover or roll back an interrupted package transaction. Committed
 * transactions are left intact; a downgrade is a new transaction. */
static inline int mulib_pkgrollback_recover(const mulib_pkgtx_backend *backend,
 const void *journal,size_t size,uint64_t *scratch,size_t cap,size_t *valid_bytes){
 return mulib_pkgtx_recover(backend,journal,size,scratch,cap,valid_bytes);
}
#ifdef __cplusplus
}
#endif
#endif
