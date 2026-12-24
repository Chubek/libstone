
/** @file mulib-coffsymbol.h
 * @brief Read ordinary COFF symbol name (inline or string table).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_COFFSYMBOL_H
#define MULIB_COFFSYMBOL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_coffsymbol_name(const unsigned char *p,size_t n,const char *tab,size_t tn,char *out,size_t cap){if(!p||n<18||!out)return 0;const char *s=(const char *)p;size_t k=0;if(!p[0]&&!p[1]&&!p[2]&&!p[3]){uint32_t o=(uint32_t)p[4]|(uint32_t)p[5]<<8|(uint32_t)p[6]<<16|(uint32_t)p[7]<<24;if(!tab||o<4||o>=tn)return 0;s=tab+o;const char *z=(const char *)memchr(s,0,tn-o);if(!z)return 0;k=(size_t)(z-s);}else while(k<8&&s[k])k++;if(k>=cap)return 0;memcpy(out,s,k);out[k]=0;return 1;}
#ifdef __cplusplus
}
#endif
#endif
