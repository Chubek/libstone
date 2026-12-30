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
