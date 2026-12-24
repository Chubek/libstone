
/** @file mulib-arselect.h
 * @brief Find first unselected archive member defining unresolved symbol.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_ARSELECT_H
#define MULIB_ARSELECT_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_arselect_choose(const size_t *members,const unsigned char *undef,const unsigned char *selected,size_t symbols,size_t count,size_t *out){if(!members||!undef||!selected||!out)return 0;for(size_t i=0;i<symbols;i++)if(members[i]<count&&undef[i]&&!selected[members[i]]){*out=members[i];return 1;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
