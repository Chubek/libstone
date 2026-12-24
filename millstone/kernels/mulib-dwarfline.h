
/** @file mulib-dwarfline.h
 * @brief DWARF special-opcode line/address register advance.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DWARFLINE_H
#define MULIB_DWARFLINE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_dwarfline_special(unsigned opcode,unsigned base,unsigned range,unsigned min_length,int line_base,uint64_t *address,int64_t *line){if(!address||!line||opcode<base||!range||!min_length)return 0;uint64_t a=(uint64_t)((opcode-base)/range)*min_length;int64_t l=(int64_t)line_base+(opcode-base)%range;if(a>UINT64_MAX-*address||(l>0&&*line>INT64_MAX-l)||(l<0&&*line<INT64_MIN-l))return 0;*address+=a;*line+=l;return 1;}
#ifdef __cplusplus
}
#endif
#endif
