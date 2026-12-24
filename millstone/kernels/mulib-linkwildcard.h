
/** @file mulib-linkwildcard.h
 * @brief Glob matching for section names (* and ?).
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKWILDCARD_H
#define MULIB_LINKWILDCARD_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkwildcard_match(const char *p,const char *s){if(!p||!s)return 0;const char *star=NULL,*back=NULL;while(*s){if(*p==63||*p==*s){p++;s++;}else if(*p==42){star=p++;back=s;}else if(star){p=star+1;s=++back;}else return 0;}while(*p==42)p++;return !*p;}
#ifdef __cplusplus
}
#endif
#endif
