/** @file mulib-linktlslayout.h
 * @brief Plan ELF static thread storage for TP-before and TP-after layouts.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_LINKTLSLAYOUT_H
#define MULIB_LINKTLSLAYOUT_H
#include "mulib-binalign.h"
#ifdef __cplusplus
extern "C" {
#endif

enum mulib_linktlslayout_variant { MULIB_LINKTLSLAYOUT_I=1, MULIB_LINKTLSLAYOUT_II=2 };
typedef struct { uint64_t memsz, filesz, align, residue; } mulib_linktlslayout_module;
typedef struct { uint64_t offset; int64_t tp_offset; } mulib_linktlslayout_slot;
typedef struct { uint64_t size, alignment, tp_offset, tcb_offset; } mulib_linktlslayout;
/* Smallest x>=v with x%align=residue; align is power of two. */
static inline int mulib_linktlslayout_align(uint64_t v,uint64_t align,uint64_t residue,uint64_t *out)
{
    uint64_t d;
    if(!out||!align||(align&(align-1))||residue>=align) return 0;
    d=(residue-v)&(align-1);
    if(d>UINT64_MAX-v) return 0;
    *out=v+d; return 1;
}
/* Caller supplies ABI-specific TCB size and alignment. Variant I has TP/TCB
 * at offset zero, modules above it. Variant II has TP/TCB after modules.
 * residue is PT_TLS virtual address mod alignment. Output slots may be
 * partially filled on error. TP offsets are signed; entire size <= INT64_MAX.
 * Allocation itself must be aligned to result.alignment. */
static inline int mulib_linktlslayout_plan(const mulib_linktlslayout_module *m,size_t n,
    enum mulib_linktlslayout_variant variant,uint64_t tcb_size,uint64_t tcb_align,
    mulib_linktlslayout_slot *slots,mulib_linktlslayout *out)
{
    mulib_linktlslayout p;
    uint64_t current=variant==MULIB_LINKTLSLAYOUT_I?tcb_size:0;
    uint64_t alignment=tcb_align;
    if((n&&(!m||!slots))||!out||(variant!=1&&variant!=2)||
       !tcb_align||(tcb_align&(tcb_align-1))||tcb_size>INT64_MAX) return 0;
    for(size_t i=0;i<n;++i) {
        if(m[i].filesz>m[i].memsz||!m[i].align||(m[i].align&(m[i].align-1))||
           m[i].residue>=m[i].align||m[i].align>INT64_MAX) return 0;
        if(m[i].align>alignment) alignment=m[i].align;
    }
    if(alignment>INT64_MAX) return 0;
    for(size_t i=0;i<n;++i) {
        uint64_t at;
        if(variant==MULIB_LINKTLSLAYOUT_I) {
            if(!mulib_linktlslayout_align(current,m[i].align,m[i].residue,&at)||
               at>INT64_MAX||m[i].memsz>(uint64_t)INT64_MAX-at) return 0;
            slots[i].offset=at; slots[i].tp_offset=(int64_t)at;
            current=at+m[i].memsz;
        } else {
            if(m[i].memsz>(uint64_t)INT64_MAX-current||
               !mulib_linktlslayout_align(current+m[i].memsz,m[i].align,
                 (0-m[i].residue)&(m[i].align-1),&at)||at>INT64_MAX) return 0;
            slots[i].offset=0; slots[i].tp_offset=-(int64_t)at;
            current=at;
        }
    }
    if(variant==MULIB_LINKTLSLAYOUT_II) {
        if(!mulib_binalign_up(current,alignment,&p.tp_offset)||p.tp_offset>INT64_MAX||
           tcb_size>(uint64_t)INT64_MAX-p.tp_offset) return 0;
        current=p.tp_offset+tcb_size;
        for(size_t i=0;i<n;++i) slots[i].offset=p.tp_offset-(uint64_t)(-slots[i].tp_offset);
    } else p.tp_offset=0;
    if(!mulib_binalign_up(current,alignment,&p.size)||p.size>INT64_MAX) return 0;
    p.tcb_offset=p.tp_offset; p.alignment=alignment; *out=p; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
