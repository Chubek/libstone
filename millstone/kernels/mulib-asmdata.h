/** @file mulib-asmdata.h
 * @brief Checked repeated data directive emission and origin padding.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ASMDATA_H
#define MULIB_ASMDATA_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "mulib-reloccheck.h"
#ifdef __cplusplus
extern "C" {
#endif

/* value is a bit pattern; signed_field uses two's-complement fitting.
 * All checks precede writes; zero count is permitted. */
static inline int mulib_asmdata_repeat(unsigned char *dst,size_t cap,size_t *used,
    uint64_t value,unsigned width,size_t count,int big_endian,int signed_field)
{
    size_t n;
    if(!used||*used>cap||(cap&&!dst)||!width||width>8||
       (big_endian!=0&&big_endian!=1)||(signed_field!=0&&signed_field!=1)||
       !mulib_reloccheck_fit(value,width*8,signed_field)||count>(cap-*used)/width) return 0;
    n=*used;
    for(size_t i=0;i<count;++i)
        for(unsigned j=0;j<width;++j)
            dst[n+i*width+j]=(unsigned char)(value>>(8*(big_endian?width-1-j:j)));
    *used=n+count*width; return 1;
}
/* Advance section-relative location counter; backwards .org rejected. */
static inline int mulib_asmdata_org(unsigned char *dst,size_t cap,size_t *used,
    size_t origin,unsigned char fill)
{
    if(!used||*used>origin||origin>cap||(cap&&!dst)) return 0;
    if(origin>*used) memset(dst+*used,fill,origin-*used);
    *used=origin; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
