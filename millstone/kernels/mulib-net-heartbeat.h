/** @file mulib-net-heartbeat.h
 * @brief Monotonic keepalive scheduling and peer liveness tracking.
 * Define MULIB_IMPL_NET_HEARTBEAT in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_NET_HEARTBEAT_H
#define MULIB_NET_HEARTBEAT_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_net_heartbeat { uint64_t interval, timeout, last_rx, last_tx, now; } mulib_net_heartbeat;
int mulib_net_heartbeat_init(mulib_net_heartbeat *,uint64_t now,uint64_t interval,uint64_t timeout);
int mulib_net_heartbeat_received(mulib_net_heartbeat *,uint64_t now);
int mulib_net_heartbeat_sent(mulib_net_heartbeat *,uint64_t now);
/* 0 idle, 1 send heartbeat, 2 peer expired, negative invalid time. */
int mulib_net_heartbeat_poll(mulib_net_heartbeat *,uint64_t now);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NET_HEARTBEAT) && !defined(MULIB_NET_HEARTBEAT_IMPLEMENTED)
#define MULIB_NET_HEARTBEAT_IMPLEMENTED
#include <errno.h>
#include <string.h>

int mulib_net_heartbeat_init(mulib_net_heartbeat *h,uint64_t now,uint64_t interval,uint64_t timeout) {
    if (!h || !interval || timeout<=interval) return -EINVAL;
    h->interval=interval;h->timeout=timeout;h->last_rx=now;h->last_tx=now;h->now=now;return 0;
}
static int mulib_net_heartbeat_time_(mulib_net_heartbeat *h,uint64_t now) {if(!h || !h->interval || now<h->now)return -EINVAL;h->now=now;return 0;}
int mulib_net_heartbeat_received(mulib_net_heartbeat *h,uint64_t now) {int rc=mulib_net_heartbeat_time_(h,now);if(!rc)h->last_rx=now;return rc;}
int mulib_net_heartbeat_sent(mulib_net_heartbeat *h,uint64_t now) {int rc=mulib_net_heartbeat_time_(h,now);if(!rc)h->last_tx=now;return rc;}
int mulib_net_heartbeat_poll(mulib_net_heartbeat *h,uint64_t now) {int rc=mulib_net_heartbeat_time_(h,now);if(rc)return rc;return now-h->last_rx>=h->timeout?2:now-h->last_tx>=h->interval?1:0;}
#endif
