
/** @file mulib-elfrelr.h
 * @brief Decode RELR words into relocation addresses.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ELFRELR_H
#define MULIB_ELFRELR_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_elfrelr_decode(const uint64_t *words,size_t n,unsigned stride,uint64_t *out,size_t cap,size_t *count){if(!words||!out||!count||(stride!=4&&stride!=8))return 0;size_t k=0;uint64_t base=0;int have=0;for(size_t i=0;i<n;i++){uint64_t w=words[i];if(stride==4&&w>UINT32_MAX)return 0;if(!(w&1)){if(w%stride||k==cap||w>UINT64_MAX-stride)return 0;out[k++]=w;base=w+stride;have=1;}else{unsigned bits=stride*8-1;if(!have||base>UINT64_MAX-(uint64_t)bits*stride)return 0;for(unsigned j=0;j<bits;j++)if(w&(UINT64_C(2)<<j)){if(k==cap)return 0;out[k++]=base+(uint64_t)j*stride;}base+=(uint64_t)bits*stride;}}*count=k;return 1;}
#ifdef __cplusplus
}
#endif
#endif
