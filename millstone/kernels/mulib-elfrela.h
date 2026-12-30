/** @file mulib-elfrela.h
 * @brief Decode ELF32/ELF64 REL and RELA records in either byte order.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFRELA_H
#define MULIB_ELFRELA_H
#include "mulib-bincursor.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { uint64_t offset; uint32_t symbol,type; int64_t addend; int explicit_addend; } mulib_elfrela;
/* For REL the caller must read the implicit addend from the target field. */
static inline int mulib_elfrela_get(const unsigned char *p,size_t n,unsigned bits,
    int be,int rela,size_t index,mulib_elfrela *out)
{
    mulib_elfrela r;
    uint64_t info,a=0;
    size_t width=bits/8,step;
    if(!p||!out||(bits!=32&&bits!=64)||(be!=0&&be!=1)||(rela!=0&&rela!=1)) return 0;
    step=width*(2+(size_t)rela);
    if(index>=n/step) return 0;
    mulib_bincursor c={p,n,index*step};
    if(!mulib_bincursor_read(&c,(unsigned)width,be,&r.offset)||
       !mulib_bincursor_read(&c,(unsigned)width,be,&info)||
       (rela&&!mulib_bincursor_read(&c,(unsigned)width,be,&a))) return 0;
    r.symbol=(uint32_t)(info>>(bits==64?32:8));
    r.type=bits==64?(uint32_t)info:(uint32_t)(info&255);
    if(bits==32&&(a&UINT64_C(0x80000000))) a|=UINT64_C(0xffffffff00000000);
    r.addend=a<=INT64_MAX?(int64_t)a:-1-(int64_t)(UINT64_MAX-a);
    r.explicit_addend=rela; *out=r; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
