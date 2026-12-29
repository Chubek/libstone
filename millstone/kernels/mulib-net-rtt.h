/** @file mulib-net-rtt.h
 * @brief Smoothed RTT, variation, bounded RTO and retransmission backoff.
 * Define MULIB_IMPL_NET_RTT in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_NET_RTT_H
#define MULIB_NET_RTT_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_net_rtt { double srtt,rttvar,rto,minimum,maximum; int sampled; } mulib_net_rtt;
int mulib_net_rtt_init(mulib_net_rtt *,double min_ms,double max_ms,double initial_ms);
int mulib_net_rtt_sample(mulib_net_rtt *,double sample_ms);
int mulib_net_rtt_timeout(mulib_net_rtt *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NET_RTT) && !defined(MULIB_NET_RTT_IMPLEMENTED)
#define MULIB_NET_RTT_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <math.h>
int mulib_net_rtt_init(mulib_net_rtt *r,double min,double max,double initial) {
    if(!r||!isfinite(min)||!isfinite(max)||!isfinite(initial)||min<=0||min>max||initial<min||initial>max||max>1e12)return -EINVAL;
    memset(r,0,sizeof *r);r->minimum=min;r->maximum=max;r->rto=initial;return 0;
}
int mulib_net_rtt_sample(mulib_net_rtt *r,double ms) {
    if(!r||r->minimum<=0||!isfinite(ms)||ms<=0||ms>1e12)return -EINVAL;
    if(!r->sampled){r->srtt=ms;r->rttvar=ms/2;r->sampled=1;}
    else {r->rttvar=.75*r->rttvar+.25*fabs(r->srtt-ms);r->srtt=.875*r->srtt+.125*ms;}
    double n=r->srtt+fmax(1.0,4*r->rttvar);r->rto=fmin(r->maximum,fmax(r->minimum,n));return 0;
}
int mulib_net_rtt_timeout(mulib_net_rtt *r) {if(!r||r->minimum<=0)return -EINVAL;r->rto=fmin(r->maximum,r->rto*2);return 0;}
#endif
