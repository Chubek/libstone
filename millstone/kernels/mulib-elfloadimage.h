/** @file mulib-elfloadimage.h
 * @brief Materialize ELF load segments into caller-owned memory.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFLOADIMAGE_H
#define MULIB_ELFLOADIMAGE_H
#include "mulib-elfloadplan.h"
#ifdef __cplusplus
extern "C" {
#endif

/* A byte-image builder, useful for emulators and offline inspection.
 * All validation precedes writes. Source, destination and plan disjoint.
 * Uncovered bytes remain unchanged; exact segment overlap rejected.
 * Does not mmap, change protection or execute code. */
static inline int mulib_elfloadimage_copy(unsigned char *dst,size_t cap,uint64_t base,
    const unsigned char *file,size_t file_size,const mulib_elfloadplan_span *s,size_t n)
{
    if((cap&&!dst)||(file_size&&!file)||(n&&!s)||cap>UINT64_MAX-base) return 0;
    for(size_t i=0;i<n;++i) {
        uint64_t delta;
        if(s[i].address<base||s[i].filesz>s[i].memsz||s[i].offset>file_size||
           s[i].filesz>file_size-s[i].offset) return 0;
        delta=s[i].address-base;
        if(delta>cap||s[i].memsz>cap-delta) return 0;
        if(!s[i].memsz) continue;
        for(size_t j=0;j<i;++j)
            if(s[j].memsz&&s[i].address<s[j].address+s[j].memsz&&
               s[j].address<s[i].address+s[i].memsz) return 0;
    }
    for(size_t i=0;i<n;++i) {
        if(!s[i].memsz) continue;
        size_t delta=(size_t)(s[i].address-base);
        if(s[i].filesz) memcpy(dst+delta,file+(size_t)s[i].offset,(size_t)s[i].filesz);
        if(s[i].memsz>s[i].filesz)
            memset(dst+delta+(size_t)s[i].filesz,0,(size_t)(s[i].memsz-s[i].filesz));
    }
    return 1;
}

#ifdef __cplusplus
}
#endif
#endif
