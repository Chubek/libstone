/** @file mulib-elfexecwrite.h
 * @brief Serialize ELF32/ELF64 executable and shared-image program headers.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFEXECWRITE_H
#define MULIB_ELFEXECWRITE_H
#include "mulib-elfloadplan.h"
#ifdef __cplusplus
extern "C" {
#endif

static inline void mulib_elfexecwrite_word(unsigned char *p,unsigned width,uint64_t v,int be)
{
    for(unsigned i=0;i<width;++i) p[be?width-1-i:i]=(unsigned char)(v>>(i*8));
}
/* Write only ELF header and program-header table at offset zero, preserving
 * payload bytes already placed by the linker. No section table. Supports
 * ET_EXEC/ET_DYN, non-extended program counts and conventional PT_LOAD
 * entries sorted by VMA. Requires a mapped header table and (if nonzero)
 * an executable entry address. PT_INTERP is checked for a single terminating
 * NUL; all other payload semantics are supplied by the caller. Transactional.
 * Input program headers must not alias destination. */
static inline int mulib_elfexecwrite_headers(unsigned char *file,size_t size,
    unsigned bits,int be,uint16_t machine,uint16_t type,uint32_t flags,
    uint64_t entry,uint64_t page,const mulib_elf_program_t *p,size_t n)
{
    size_t eh,ph,head;
    uint64_t prev=0;
    int seen=0,mapped=0,executable=0,interp=0,seen_load=0;
    if(!file||!p||!machine||(bits!=32&&bits!=64)||(be!=0&&be!=1)||
       (type!=2&&type!=3)||!n||n>=65535||!page||(page&(page-1))||
       (bits==32&&entry>UINT32_MAX)) return 0;
    eh=bits==64?64:52; ph=bits==64?56:32;
    if(size<eh||n>(size-eh)/ph) return 0;
    head=eh+n*ph;
    for(size_t i=0;i<n;++i) {
        mulib_elf_program_t x=p[i];
        if(x.offset>size||x.filesz>size-x.offset||x.memsz>UINT64_MAX-x.vaddr||
           (x.alignment>1&&(x.alignment&(x.alignment-1)))) return 0;
        if(bits==32&&(x.offset>UINT32_MAX||x.vaddr>UINT32_MAX||x.paddr>UINT32_MAX||
           x.filesz>UINT32_MAX||x.memsz>UINT32_MAX||x.alignment>UINT32_MAX||
           x.memsz>UINT64_C(0x100000000)-x.vaddr)) return 0;
        if(x.type==1) {
            mulib_elfloadplan_span span;
            if((seen&&x.vaddr<prev)||!mulib_elfloadplan_segment(x,size,0,page,&span)) return 0;
            seen=seen_load=1; prev=x.vaddr;
            if(!x.offset&&x.filesz>=head) mapped=1;
            if((x.flags&1u)&&entry>=x.vaddr&&entry-x.vaddr<x.filesz) executable=1;
        } else if(x.type==3) {
            const unsigned char *s;
            if(interp||seen_load||x.offset<head||x.filesz<2) return 0;
            interp=1; s=file+(size_t)x.offset;
            if(!s[0]||s[x.filesz-1]||memchr(s,0,(size_t)x.filesz-1)) return 0;
        }
    }
    if(!mapped||(entry&&!executable)||(type==2&&!executable)) return 0;
    memset(file,0,head);
    memcpy(file,"\177ELF",4); file[4]=(unsigned char)(bits==64?2:1);
    file[5]=(unsigned char)(be?2:1); file[6]=1;
    mulib_elfexecwrite_word(file+16,2,type,be); mulib_elfexecwrite_word(file+18,2,machine,be);
    mulib_elfexecwrite_word(file+20,4,1,be);
    if(bits==64) {
        mulib_elfexecwrite_word(file+24,8,entry,be); mulib_elfexecwrite_word(file+32,8,eh,be);
        mulib_elfexecwrite_word(file+48,4,flags,be);
        mulib_elfexecwrite_word(file+52,2,eh,be); mulib_elfexecwrite_word(file+54,2,ph,be);
        mulib_elfexecwrite_word(file+56,2,n,be);
    } else {
        mulib_elfexecwrite_word(file+24,4,entry,be); mulib_elfexecwrite_word(file+28,4,eh,be);
        mulib_elfexecwrite_word(file+36,4,flags,be);
        mulib_elfexecwrite_word(file+40,2,eh,be); mulib_elfexecwrite_word(file+42,2,ph,be);
        mulib_elfexecwrite_word(file+44,2,n,be);
    }
    for(size_t i=0;i<n;++i) {
        unsigned char *q=file+eh+i*ph;
        mulib_elf_program_t x=p[i];
        mulib_elfexecwrite_word(q,4,x.type,be);
        if(bits==64) {
            mulib_elfexecwrite_word(q+4,4,x.flags,be); mulib_elfexecwrite_word(q+8,8,x.offset,be);
            mulib_elfexecwrite_word(q+16,8,x.vaddr,be); mulib_elfexecwrite_word(q+24,8,x.paddr,be);
            mulib_elfexecwrite_word(q+32,8,x.filesz,be); mulib_elfexecwrite_word(q+40,8,x.memsz,be);
            mulib_elfexecwrite_word(q+48,8,x.alignment,be);
        } else {
            mulib_elfexecwrite_word(q+4,4,x.offset,be); mulib_elfexecwrite_word(q+8,4,x.vaddr,be);
            mulib_elfexecwrite_word(q+12,4,x.paddr,be); mulib_elfexecwrite_word(q+16,4,x.filesz,be);
            mulib_elfexecwrite_word(q+20,4,x.memsz,be); mulib_elfexecwrite_word(q+24,4,x.flags,be);
            mulib_elfexecwrite_word(q+28,4,x.alignment,be);
        }
    }
    return 1;
}

#ifdef __cplusplus
}
#endif
#endif
