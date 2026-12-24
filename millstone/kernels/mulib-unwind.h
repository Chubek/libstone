
/** @file mulib-unwind.h
 * @brief Walk frame chain through trusted bounded memory callback.
 * Bounded static-inline C11 API; see manual/binary-toolchain.md. */
#ifndef MULIB_UNWIND_H
#define MULIB_UNWIND_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_unwind_walk(uint64_t fp,size_t width,int (*read)(void *,uint64_t,uint64_t *),void *ctx,uint64_t *pcs,size_t cap,size_t *used){if(!read||!pcs||!used||(width!=4&&width!=8))return 0;size_t n=0;while(fp&&n<cap){uint64_t next,pc;if(fp>UINT64_MAX-width||!read(ctx,fp,&next)||!read(ctx,fp+width,&pc)|| (next&&next<=fp))return 0;pcs[n++]=pc;fp=next;}*used=n;return 1;}
#ifdef __cplusplus
}
#endif
#endif
