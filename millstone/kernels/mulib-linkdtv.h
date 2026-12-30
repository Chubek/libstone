/** @file mulib-linkdtv.h
 * @brief Manage caller-owned dynamic TLS slots with module identity checks.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_LINKDTV_H
#define MULIB_LINKDTV_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { void *block; size_t size; uint64_t identity; } mulib_linkdtv_slot;
/* Slot index zero is reserved. A nonzero identity is a unique module
 * incarnation token, supplied by the loader. No allocation, locks or
 * freeing: caller serializes access and owns old/current blocks. */
static inline int mulib_linkdtv_exchange(mulib_linkdtv_slot *a,size_t n,size_t module,
    uint64_t identity,void *block,size_t size,mulib_linkdtv_slot *old)
{
    mulib_linkdtv_slot next;
    if(!a||!old||!module||module>=n||(!identity&&(block||size))||
       (!block&&size)||(identity&&!block)) return 0;
    next.block=block; next.size=size; next.identity=identity;
    *old=a[module]; a[module]=next; return 1;
}
/* Bounds check against active incarnation, including one-past for zero size. */
static inline int mulib_linkdtv_address(const mulib_linkdtv_slot *a,size_t n,size_t module,
    uint64_t identity,size_t offset,size_t size,void **out)
{
    if(!a||!out||!module||module>=n||!identity||a[module].identity!=identity||
       !a[module].block||offset>a[module].size||size>a[module].size-offset) return 0;
    *out=(unsigned char *)a[module].block+offset; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
