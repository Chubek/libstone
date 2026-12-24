
/** @file mulib-plt.h
 * @brief AMD64 eager PLT jump through RIP-relative GOT slot.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_PLT_H
#define MULIB_PLT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#include "mulib-reloccheck.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_plt_amd64(unsigned char *p,size_t n,uint64_t stub,uint64_t got){if(!p||n<6||stub>UINT64_MAX-6)return 0;uint64_t v=got-(stub+6);if(!mulib_reloccheck_fit(v,32,1))return 0;p[0]=255;p[1]=37;for(unsigned i=0;i<4;i++)p[2+i]=(unsigned char)(v>>(8*i));return 1;}
#ifdef __cplusplus
}
#endif
#endif
