
/** @file mulib-linkorder.h
 * @brief Stable sort indices by explicit priority.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_LINKORDER_H
#define MULIB_LINKORDER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_linkorder_stable(size_t *out,const int *priority,size_t n){if((!out||!priority)&&n)return 0;for(size_t i=0;i<n;i++){size_t j=i;while(j&&priority[out[j-1]]>priority[i]){out[j]=out[j-1];j--;}out[j]=i;}return 1;}
#ifdef __cplusplus
}
#endif
#endif
