
/** @file mulib-dwarfrange.h
 * @brief Lookup address in half-open range table.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_DWARFRANGE_H
#define MULIB_DWARFRANGE_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct{uint64_t lo,hi;} mulib_dwarfrange;
static inline int mulib_dwarfrange_find(const mulib_dwarfrange *a,size_t n,uint64_t pc,size_t *index){if(!a||!index)return 0;for(size_t i=0;i<n;i++)if(a[i].lo<=pc&&pc<a[i].hi){*index=i;return 1;}return 0;}
#ifdef __cplusplus
}
#endif
#endif
