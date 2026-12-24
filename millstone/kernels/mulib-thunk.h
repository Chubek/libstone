
/** @file mulib-thunk.h
 * @brief AMD64 absolute indirect jump thunk (14 bytes).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_THUNK_H
#define MULIB_THUNK_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_thunk_amd64(unsigned char *p,size_t n,uint64_t target){if(!p||n<14)return 0;p[0]=255;p[1]=37;memset(p+2,0,4);for(unsigned i=0;i<8;i++)p[6+i]=(unsigned char)(target>>(8*i));return 1;}
#ifdef __cplusplus
}
#endif
#endif
