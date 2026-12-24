
/** @file mulib-strtab.h
 * @brief Bounded deduplicating string table.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_STRTAB_H
#define MULIB_STRTAB_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{char *p;size_t n,cap;} mulib_strtab;
static inline int mulib_strtab_intern(mulib_strtab *t,const char *s,size_t *out){if(!t||!t->p||!s||!out||t->n>t->cap)return 0;size_t n=strlen(s)+1;for(size_t i=0;i<t->n;){const char *z=(const char *)memchr(t->p+i,0,t->n-i);if(!z)return 0;size_t k=(size_t)(z-t->p-i)+1;if(k==n&&!memcmp(t->p+i,s,n)){*out=i;return 1;}i+=k;}if(n>t->cap-t->n)return 0;*out=t->n;memmove(t->p+t->n,s,n);t->n+=n;return 1;}
#ifdef __cplusplus
}
#endif
#endif
