
/** @file mulib-coffbigobj.h
 * @brief Validate bigobj signature class ID and read section count.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_COFFBIGOBJ_H
#define MULIB_COFFBIGOBJ_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_coffbigobj_sections(const unsigned char *p,size_t n,uint32_t *out){static const unsigned char id[]={0xc7,0xa1,0xba,0xd1,0xee,0xba,0xa9,0x4b,0xaf,0x20,0xfa,0xf6,0x6a,0xa4,0xdc,0xb8};if(!p||!out||n<56||p[0]||p[1]||p[2]!=255||p[3]!=255||p[4]<2||p[5]||memcmp(p+12,id,16))return 0;*out=(uint32_t)p[44]|(uint32_t)p[45]<<8|(uint32_t)p[46]<<16|(uint32_t)p[47]<<24;return 1;}
#ifdef __cplusplus
}
#endif
#endif
