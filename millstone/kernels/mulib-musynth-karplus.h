/* SPDX-License-Identifier: MIT
 * @file mulib-musynth-karplus.h
 * Karplus–Strong plucked string with caller-excited delay ring.
 * Caller-owned storage. Unless stated otherwise, functions require exclusive
 * access to mutable state and valid finite parameters and buffers of the indicated size.
 */
#ifndef MULIB_MUSYNTH_KARPLUS_H
#define MULIB_MUSYNTH_KARPLUS_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include <string.h>
#include <limits.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct{float *line;size_t n,cursor;double damping;}mulib_musynth_karplus;
static inline float mulib_musynth_karplus_tick(mulib_musynth_karplus *s){size_t next=(s->cursor+1)%s->n;float y=s->line[s->cursor];s->line[s->cursor]=(float)(s->damping*.5*(y+s->line[next]));s->cursor=next;return y;}
#ifdef __cplusplus
}
#endif
#endif
