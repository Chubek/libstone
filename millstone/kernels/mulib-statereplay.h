/* Replay contiguous event references through a host callback.
 * Define MULIB_IMPL_STATEREPLAY in exactly one C translation unit.
 * See manual/mulib-statereplay.md for scope and ownership.
 */
#ifndef MULIB_STATEREPLAY_H
#define MULIB_STATEREPLAY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t seq,payload;} mulib_statereplay_event;
typedef int (*mulib_statereplay_apply_fn)(void *,const mulib_statereplay_event *);
int mulib_statereplay_replay(const mulib_statereplay_event *e,size_t n,uint64_t *checkpoint,mulib_statereplay_apply_fn apply,void *ctx);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_STATEREPLAY) && !defined(MULIB_STATEREPLAY_IMPLEMENTED)
#define MULIB_STATEREPLAY_IMPLEMENTED
int mulib_statereplay_replay(const mulib_statereplay_event *e,size_t n,uint64_t *checkpoint,mulib_statereplay_apply_fn apply,void *ctx){
    if(!e||!checkpoint||!apply)return 0;
    for(size_t i=0;i<n;i++){
        if(e[i].seq<=*checkpoint)continue;
        if(*checkpoint==UINT64_MAX||e[i].seq!=*checkpoint+1||!apply(ctx,e+i))return 0;
        *checkpoint=e[i].seq;
    }
    return 1;
}
#endif

/* Intellimart extended API: header-only, caller-owned state. */
#ifndef MULIB_STATEREPLAY_EXT_H
#define MULIB_STATEREPLAY_EXT_H
#include "detail/mulib-intellimart-core.h"
static inline int mulib_statereplay_ordered(const mulib_statereplay_event *e,size_t n,uint64_t *checkpoint,mulib_statereplay_apply_fn apply,void *ctx) {
    if((!e&&n)||!checkpoint||!apply)return 0;
    uint64_t seq=*checkpoint;
    for(size_t i=0;i<n;i++){
        if(!e[i].seq||(i&&e[i].seq<=e[i-1].seq))return 0;
        if(e[i].seq<=*checkpoint)continue;
        if(seq==UINT64_MAX||e[i].seq!=seq+1)return 0;
        seq=e[i].seq;
    }
    for(size_t i=0;i<n;i++)if(e[i].seq>*checkpoint){
        if(!apply(ctx,e+i))return 0;
        *checkpoint=e[i].seq;
    }
    return 1;
}
#endif /* MULIB_STATEREPLAY_EXT_H */
