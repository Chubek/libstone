/* Track out-of-order sequences in a bounded 64-entry window.
 * Define MULIB_IMPL_GAPTRACKER in exactly one C translation unit.
 * See manual/mulib-gaptracker.md for scope and ownership.
 */
#ifndef MULIB_GAPTRACKER_H
#define MULIB_GAPTRACKER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t contiguous,mask;} mulib_gaptracker_state;
int mulib_gaptracker_observe(mulib_gaptracker_state *s,uint64_t seq);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_GAPTRACKER) && !defined(MULIB_GAPTRACKER_IMPLEMENTED)
#define MULIB_GAPTRACKER_IMPLEMENTED
int mulib_gaptracker_observe(mulib_gaptracker_state *s,uint64_t seq){
    if(!s||!seq)return 0;
    uint64_t room=UINT64_MAX-s->contiguous;
    if((room<64&&(s->mask>>room))||(s->mask&1))return 0;
    if(seq<=s->contiguous)return 2;
    uint64_t d=seq-s->contiguous;
    if(d>64)return 0;
    uint64_t bit=UINT64_C(1)<<(d-1);
    if(s->mask&bit)return 2;
    s->mask|=bit;
    while(s->mask&1){
        s->contiguous++;
        s->mask>>=1;
    }
    return 1;
}
#endif
