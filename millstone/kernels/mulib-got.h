
/** @file mulib-got.h
 * @brief Assign stable GOT entry offsets by symbol ID.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_GOT_H
#define MULIB_GOT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_got_slot(size_t *slots,size_t count,size_t symbol,size_t width,size_t *next,size_t *offset){if(!slots||!next||!offset||symbol>=count||!width)return 0;if(slots[symbol]==SIZE_MAX){if(width>SIZE_MAX-*next)return 0;slots[symbol]=*next;*next+=width;}*offset=slots[symbol];return 1;}
#ifdef __cplusplus
}
#endif
#endif
