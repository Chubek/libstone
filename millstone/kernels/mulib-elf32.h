
/** @file mulib-elf32.h
 * @brief ELF header validation and machine extraction.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELF32_H
#define MULIB_ELF32_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "detail/mulib-elf-object-write.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elf32_header(const unsigned char *p,size_t n,unsigned *machine){if(!p||!machine||n<52||memcmp(p,"\177ELF",4)||p[4]!=1||(p[5]!=1&&p[5]!=2)||p[6]!=1)return 0;*machine=p[5]==1?(unsigned)p[18]|(unsigned)p[19]<<8:(unsigned)p[19]|(unsigned)p[18]<<8;return 1;}
static inline int mulib_elf32_write(const mulib_objmodel *m,unsigned char *p,size_t capacity,size_t *used){return mulib_detail_elf_write(m,32,p,capacity,used);}
#ifdef __cplusplus
}
#endif
#endif
