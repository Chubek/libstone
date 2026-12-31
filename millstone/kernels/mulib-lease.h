/* Local lease issuance with monotonically increasing fencing tokens.
 * Define MULIB_IMPL_LEASE in exactly one C translation unit.
 * See manual/mulib-lease.md for scope and ownership.
 */
#ifndef MULIB_LEASE_H
#define MULIB_LEASE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t owner,until,fence;} mulib_lease_state;
int mulib_lease_acquire(mulib_lease_state *s,uint64_t owner,uint64_t now,uint64_t duration);
int mulib_lease_valid(const mulib_lease_state *s,uint64_t owner,uint64_t fence,uint64_t now);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_LEASE) && !defined(MULIB_LEASE_IMPLEMENTED)
#define MULIB_LEASE_IMPLEMENTED
int mulib_lease_acquire(mulib_lease_state *s,uint64_t owner,uint64_t now,uint64_t duration){
    if(!s||!owner||!duration||duration>UINT64_MAX-now||s->until>now||s->fence==UINT64_MAX)return 0;
    s->owner=owner;
    s->until=now+duration;
    s->fence++;
    return 1;
}
int mulib_lease_valid(const mulib_lease_state *s,uint64_t owner,uint64_t fence,uint64_t now){
    return s&&owner&&s->owner==owner&&s->fence==fence&&now<s->until;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_LEASE_EXT_H
#define MULIB_LEASE_EXT_H
#include "detail/mulib-intellimart-core.h"
static inline int mulib_lease_renew(mulib_lease_state *s,uint64_t owner,uint64_t fence,uint64_t now,uint64_t duration) {
    if(!duration||duration>UINT64_MAX-now||!mulib_lease_valid(s,owner,fence,now)||now+duration<s->until)return 0;
    s->until=now+duration;return 1;
}
static inline int mulib_lease_release(mulib_lease_state *s,uint64_t owner,uint64_t fence,uint64_t now) {
    if(!mulib_lease_valid(s,owner,fence,now))return 0;
    s->owner=0;s->until=now;return 1;
}
#endif /* MULIB_LEASE_EXT_H */
