/** @file mulib-net-replay-window.h
 * @brief Sliding 128-packet duplicate/replay rejection for authenticated sequences.
 * Define MULIB_IMPL_NET_REPLAY_WINDOW in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_NET_REPLAY_WINDOW_H
#define MULIB_NET_REPLAY_WINDOW_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_net_replay_window { uint64_t high,low_bits,high_bits; int initialized; } mulib_net_replay_window;
void mulib_net_replay_init(mulib_net_replay_window *);
/* 1 accepted, 0 duplicate or too old. Call only AFTER verifying authentication. */
int mulib_net_replay_accept(mulib_net_replay_window *,uint64_t sequence);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_NET_REPLAY_WINDOW) && !defined(MULIB_NET_REPLAY_WINDOW_IMPLEMENTED)
#define MULIB_NET_REPLAY_WINDOW_IMPLEMENTED
#include <errno.h>
#include <string.h>

void mulib_net_replay_init(mulib_net_replay_window *w) {if(w)memset(w,0,sizeof *w);}
int mulib_net_replay_accept(mulib_net_replay_window *w,uint64_t n) {
    if(!w)return 0;
    if(!w->initialized){w->initialized=1;w->high=n;w->low_bits=1;return 1;}
    if(n>w->high){
        uint64_t d=n-w->high;
        if(d>=128){w->high_bits=0;w->low_bits=0;}
        else if(d>=64){w->high_bits=w->low_bits<<(d-64);w->low_bits=0;}
        else{w->high_bits=(w->high_bits<<d)|(w->low_bits>>(64-d));w->low_bits<<=d;}
        w->high=n;w->low_bits|=1;return 1;
    }
    uint64_t d=w->high-n;if(d>=128)return 0;uint64_t *bits=d<64?&w->low_bits:&w->high_bits;
    uint64_t bit=UINT64_C(1)<<(d%64);if(*bits&bit)return 0;*bits|=bit;return 1;
}
#endif
