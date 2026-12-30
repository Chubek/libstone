/** @file mulib-elfloadreloc.h
 * @brief Apply selected ELF64 dynamic RELA relocations with resolved symbol/TLS values.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFLOADRELOC_H
#define MULIB_ELFLOADRELOC_H
#include "mulib-elfrela.h"
#include "mulib-relocfield.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Resolved values supplied by the linker. tp_offset is a signed bit
 * pattern; dtp_offset includes any ABI-specific DTP bias (e.g. RISC-V).
 * A zero-valued weak definition is represented with resolved=1.
 * Module ID zero is invalid for DTPMOD. No IFUNC, COPY, TLSDESC or lazy PLT. */
typedef struct {
    uint64_t address, module_id, dtp_offset, tp_offset;
    int resolved, tls;
} mulib_elfloadreloc_symbol;
enum { MULIB_ELFLOADRELOC_OK=1, MULIB_ELFLOADRELOC_BAD=0,
       MULIB_ELFLOADRELOC_UNSUPPORTED=-1, MULIB_ELFLOADRELOC_UNRESOLVED=-2 };
static inline int mulib_elfloadreloc_apply(unsigned char *p,size_t n,unsigned machine,
    int be,mulib_elfrela r,uint64_t bias,const mulib_elfloadreloc_symbol *s)
{
    enum { ABS, PTR, BASE, MOD, DTP, TP } kind;
    uint64_t v=0;
    mulib_relocdesc d={0,8,64,0,0,0};
    if((be!=0&&be!=1)||!r.explicit_addend) return MULIB_ELFLOADRELOC_BAD;
    if(machine!=62&&machine!=183&&machine!=243) return MULIB_ELFLOADRELOC_UNSUPPORTED;
    if(r.type==0) return MULIB_ELFLOADRELOC_OK;
    if(machine==62) {
        switch(r.type) {
            case 1: kind=ABS; break;
            case 6: case 7: kind=PTR; break;
            case 8: case 38: kind=BASE; break;
            case 16: kind=MOD; break;
            case 17: kind=DTP; break;
            case 18: kind=TP; break;
            default: return MULIB_ELFLOADRELOC_UNSUPPORTED;
        }
    } else if(machine==183) {
        switch(r.type) {
            case 257: case 1025: case 1026: kind=ABS; break;
            case 1027: kind=BASE; break;
            case 1028: kind=MOD; break;
            case 1029: kind=DTP; break;
            case 1030: kind=TP; break;
            default: return MULIB_ELFLOADRELOC_UNSUPPORTED;
        }
    } else {
        switch(r.type) {
            case 2: kind=ABS; break;
            case 3: kind=BASE; break;
            case 5: kind=PTR; break;
            case 7: kind=MOD; break;
            case 9: kind=DTP; break;
            case 11: kind=TP; break;
            default: return MULIB_ELFLOADRELOC_UNSUPPORTED;
        }
    }
    if(kind==BASE) {
        if(r.symbol) return MULIB_ELFLOADRELOC_BAD;
        v=bias+(uint64_t)r.addend;
    } else {
        if(!s||!s->resolved) return MULIB_ELFLOADRELOC_UNRESOLVED;
        if((kind==MOD||kind==DTP||kind==TP)!=!!s->tls) return MULIB_ELFLOADRELOC_BAD;
        switch(kind) {
            case ABS: v=s->address+(uint64_t)r.addend; break;
            case PTR: v=s->address; break;
            case MOD: if(!s->module_id) return MULIB_ELFLOADRELOC_BAD; v=s->module_id; break;
            case DTP: v=s->dtp_offset+(uint64_t)r.addend; break;
            case TP: v=s->tp_offset+(uint64_t)r.addend; break;
            default: return MULIB_ELFLOADRELOC_BAD;
        }
    }
    return mulib_relocfield_apply(p,n,d,v,be);
}

#ifdef __cplusplus
}
#endif
#endif
