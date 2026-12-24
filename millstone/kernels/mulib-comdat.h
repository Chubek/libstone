
/** @file mulib-comdat.h
 * @brief Select first prevailing COMDAT signature (ELF ANY policy).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_COMDAT_H
#define MULIB_COMDAT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_comdat_select(const char *const *names,size_t n,unsigned char *keep){if((!names||!keep)&&n)return 0;for(size_t i=0;i<n;i++)if(!names[i])return 0;for(size_t i=0;i<n;i++){keep[i]=1;for(size_t j=0;j<i;j++)if(!strcmp(names[i],names[j])){keep[i]=0;break;}}return 1;}
#ifdef __cplusplus
}
#endif
#endif
