/* Advance a signed aggregate and checkpoint together in memory.
 * Define MULIB_IMPL_PROJECTION in exactly one C translation unit.
 * See manual/mulib-projection.md for scope and ownership.
 */
#ifndef MULIB_PROJECTION_H
#define MULIB_PROJECTION_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t seq;int64_t value;} mulib_projection_state;
int mulib_projection_apply(mulib_projection_state *s,uint64_t seq,int64_t delta);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_PROJECTION) && !defined(MULIB_PROJECTION_IMPLEMENTED)
#define MULIB_PROJECTION_IMPLEMENTED
int mulib_projection_apply(mulib_projection_state *s,uint64_t seq,int64_t delta){
    if(!s||s->seq==UINT64_MAX||seq!=s->seq+1||(delta>0&&s->value>INT64_MAX-delta)||(delta<0&&s->value<INT64_MIN-delta))return 0;
    s->value+=delta;
    s->seq=seq;
    return 1;
}
#endif
