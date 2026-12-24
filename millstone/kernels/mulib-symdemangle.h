
/** @file mulib-symdemangle.h
 * @brief Decode Itanium unqualified source names.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_SYMDEMANGLE_H
#define MULIB_SYMDEMANGLE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_symdemangle_name(const char *s,char *out,size_t cap){if(!s||!out||strncmp(s,"_Z",2))return 0;s+=2;size_t n=0;if(*s<'1'||*s>'9')return 0;while(*s>='0'&&*s<='9'){unsigned d=(unsigned)(*s++-'0');if(n>(SIZE_MAX-d)/10)return 0;n=n*10+d;}if(n!=strlen(s)||n>=cap)return 0;memcpy(out,s,n+1);return 1;}
#ifdef __cplusplus
}
#endif
#endif
