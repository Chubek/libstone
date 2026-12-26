/* SPDX-License-Identifier: MIT
 * @file mulib-midi-cc.h
 * Controller bank, paired 14-bit controls and RPN/NRPN data entry.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MIDI_CC_H
#define MULIB_MIDI_CC_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint8_t cc[128];uint16_t selection,value;bool nrpn,selected;}mulib_midi_cc;
static inline void mulib_midi_cc_feed(mulib_midi_cc *s,uint8_t cc,uint8_t value){
    if(cc>=128||value>=128)return;
    s->cc[cc]=value;
    if(cc==98||cc==99||cc==100||cc==101){s->nrpn=cc==98||cc==99;s->selection=(uint16_t)(s->nrpn?128*s->cc[99]+s->cc[98]:128*s->cc[101]+s->cc[100]);s->selected=s->selection!=16383;}
    if(s->selected&&(cc==6||cc==38))s->value=(uint16_t)(128*s->cc[6]+s->cc[38]);
    if(s->selected&&cc==96&&s->value<16383)++s->value;
    if(s->selected&&cc==97&&s->value)--s->value;
}
static inline unsigned mulib_midi_cc_14(const mulib_midi_cc *s,unsigned cc){return cc<32?128u*s->cc[cc]+s->cc[cc+32]:0;}
#ifdef __cplusplus
}
#endif
#endif
