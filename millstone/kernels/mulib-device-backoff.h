/* Capped exponential backoff with caller-entropy full jitter. */
#ifndef MULIB_DEVICE_BACKOFF_H
#define MULIB_DEVICE_BACKOFF_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t base,maximum;uint32_t attempt;} mulib_device_backoff;
static inline int mulib_device_backoff_next(mulib_device_backoff *s,uint64_t entropy,uint64_t *delay) {
    if(!s||!delay||!s->base||s->maximum<s->base)return 0;
    uint64_t bound=s->base;
    for(uint32_t i=0;i<s->attempt&&bound<s->maximum;i++)bound=bound>s->maximum/2?s->maximum:bound*2;
    *delay=bound==UINT64_MAX?entropy:entropy%(bound+1);
    if(s->attempt<UINT32_MAX)s->attempt++;
    return 1;
}
static inline void mulib_device_backoff_reset(mulib_device_backoff *s){if(s)s->attempt=0;}
#endif /* MULIB_DEVICE_BACKOFF_H */
