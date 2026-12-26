/* SPDX-License-Identifier: MIT
 * @file mulib-audio-timecode.h
 * Non-drop and 29.97/59.94 drop-frame SMPTE conversion.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_AUDIO_TIMECODE_H
#define MULIB_AUDIO_TIMECODE_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{unsigned hour,minute,second,frame;}mulib_audio_timecode;
static inline bool mulib_audio_timecode_encode(mulib_audio_timecode t,unsigned fps,bool drop,uint64_t *frame){
    if(!fps||fps>120||t.hour>=24||t.minute>=60||t.second>=60||t.frame>=fps||(drop&&fps!=30&&fps!=60))return false;
    unsigned d=drop?fps/15:0,total=t.hour*60+t.minute;if(d&&t.minute%10&&t.second==0&&t.frame<d)return false;
    *frame=((uint64_t)total*60+t.second)*fps+t.frame-d*(total-total/10);return true;
}
static inline bool mulib_audio_timecode_decode(uint64_t frame,unsigned fps,bool drop,mulib_audio_timecode *t){
    if(!fps||fps>120||(drop&&fps!=30&&fps!=60))return false;
    unsigned d=drop?fps/15:0;uint64_t ten=(uint64_t)fps*600-9*d;if(frame>=ten*144)return false;
    uint64_t n=frame,rem=frame%ten;n+=9*d*(frame/ten);
    if(d&&rem>=d)n+=d*((rem-d)/(fps*60-d));
    t->frame=(unsigned)(n%fps);n/=fps;t->second=(unsigned)(n%60);n/=60;t->minute=(unsigned)(n%60);t->hour=(unsigned)(n/60);return true;
}
#ifdef __cplusplus
}
#endif
#endif
