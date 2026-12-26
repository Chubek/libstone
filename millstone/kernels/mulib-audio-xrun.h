/* SPDX-License-Identifier: MIT
 * @file mulib-audio-xrun.h
 * Render-thread owned deadline telemetry using caller-supplied nanoseconds.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_XRUN_H
#define MULIB_AUDIO_XRUN_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t callbacks,missed,worst_ns,elapsed_ns;}mulib_audio_xrun;
static inline void mulib_audio_xrun_update(mulib_audio_xrun *s,uint64_t elapsed,uint64_t deadline){
    if(s->callbacks<UINT64_MAX)++s->callbacks;
    if(elapsed>deadline&&s->missed<UINT64_MAX)++s->missed;
    if(elapsed>s->worst_ns)s->worst_ns=elapsed;
    s->elapsed_ns=elapsed>UINT64_MAX-s->elapsed_ns?UINT64_MAX:s->elapsed_ns+elapsed;
}
#ifdef __cplusplus
}
#endif
#endif
