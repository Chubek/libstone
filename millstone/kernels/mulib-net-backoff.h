/** @file mulib-net-backoff.h
 * @brief Bounded exponential retry delays with caller-provided jitter entropy.
 * Define MULIB_IMPL_NET_BACKOFF in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_NET_BACKOFF_H
#define MULIB_NET_BACKOFF_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_net_backoff { uint64_t base, maximum, current; uint32_t attempts, limit; } mulib_net_backoff;
int mulib_net_backoff_init(mulib_net_backoff *,uint64_t base_ms,uint64_t max_ms,uint32_t limit);
void mulib_net_backoff_reset(mulib_net_backoff *);
int mulib_net_backoff_next(mulib_net_backoff *,uint64_t entropy,uint64_t *delay_ms);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NET_BACKOFF) && !defined(MULIB_NET_BACKOFF_IMPLEMENTED)
#define MULIB_NET_BACKOFF_IMPLEMENTED
#include <errno.h>
#include <string.h>

int mulib_net_backoff_init(mulib_net_backoff *b,uint64_t base,uint64_t max,uint32_t limit) {
    if (!b || !base || base>max || !limit) return -EINVAL;
    b->base=base; b->maximum=max; b->current=base; b->attempts=0; b->limit=limit; return 0;
}
void mulib_net_backoff_reset(mulib_net_backoff *b) { if (b) {b->current=b->base;b->attempts=0;} }
int mulib_net_backoff_next(mulib_net_backoff *b,uint64_t entropy,uint64_t *delay) {
    if (!b || !delay || !b->base || b->current<b->base || b->current>b->maximum) return -EINVAL;
    if (b->attempts>=b->limit) return -ETIMEDOUT;
    uint64_t half=b->current/2; *delay=half+entropy%(b->current-half+1);
    /* At least one millisecond prevents busy-loop retries. */
    if (!*delay) *delay=1;
    b->current=b->current>b->maximum/2 ? b->maximum : b->current*2; ++b->attempts; return 0;
}
#endif
