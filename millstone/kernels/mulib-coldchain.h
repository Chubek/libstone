/* Accumulate excursion time under a caller-supplied threshold with sample-and-hold semantics.
 * Define MULIB_IMPL_COLDCHAIN in exactly one C translation unit.
 * See manual/mulib-coldchain.md for scope and ownership.
 */
#ifndef MULIB_COLDCHAIN_H
#define MULIB_COLDCHAIN_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t last,excursion;double value;int initialized;} mulib_coldchain_state;
int mulib_coldchain_sample(mulib_coldchain_state *s,uint64_t time,double value,double low,double high);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_COLDCHAIN) && !defined(MULIB_COLDCHAIN_IMPLEMENTED)
#define MULIB_COLDCHAIN_IMPLEMENTED
int mulib_coldchain_sample(mulib_coldchain_state *s,uint64_t time,double value,double low,double high){
    if(!s||!isfinite(value)||!isfinite(low)||!isfinite(high)||low>high||(s->initialized&&(time<s->last||!isfinite(s->value))))return 0;
    uint64_t d=s->initialized&&(s->value<low||s->value>high)?time-s->last:0;
    if(d>UINT64_MAX-s->excursion)return 0;
    s->excursion+=d;
    s->last=time;
    s->value=value;
    s->initialized=1;
    return 1;
}
#endif
