/** @file mulib-elfloadplan.h
 * @brief Plan ELF PT_LOAD file/zero extents and address translations.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFLOADPLAN_H
#define MULIB_ELFLOADPLAN_H
#include "mulib-elf.h"
#include "mulib-binalign.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t address, offset, filesz, memsz; /* exact runtime interval */
    uint64_t page_start, page_end, file_page, file_page_end; /* virtual page intervals */
    unsigned flags;
} mulib_elfloadplan_span;
/* Compute one load segment. page_end/file_page_end are exclusive virtual
 * addresses; file_page is the rounded file offset. No mapping is performed.
 * p_align 0/1 is accepted; larger alignment and page congruence enforced. */
static inline int mulib_elfloadplan_segment(mulib_elf_program_t p,uint64_t file_size,
    uint64_t bias,uint64_t page,mulib_elfloadplan_span *out)
{
    mulib_elfloadplan_span s;
    if(!out||p.type!=1||!page||(page&(page-1))||(bias&(page-1))||
       (p.flags&~7u)||p.filesz>p.memsz||p.offset>file_size||p.filesz>file_size-p.offset||
       (p.alignment>1&&((p.alignment&(p.alignment-1))||
         ((p.offset^p.vaddr)&(p.alignment-1))||(bias&(p.alignment-1))))||
       ((p.offset^p.vaddr)&(page-1))||p.vaddr>UINT64_MAX-bias) return 0;
    s.address=p.vaddr+bias;
    if(p.memsz>UINT64_MAX-s.address) return 0;
    s.offset=p.offset; s.filesz=p.filesz; s.memsz=p.memsz; s.flags=p.flags;
    s.page_start=s.address&~(page-1); s.file_page=p.offset&~(page-1);
    s.page_end=s.file_page_end=s.page_start;
    if(p.memsz&&!mulib_binalign_up(s.address+p.memsz,page,&s.page_end)) return 0;
    if(p.filesz&&!mulib_binalign_up(s.address+p.filesz,page,&s.file_page_end)) return 0;
    *out=s; return 1;
}
/* Translate a virtual address interval to a file offset. Reject BSS and
 * ambiguous overlapping file mappings with different offsets. */
static inline int mulib_elfloadplan_file(const mulib_elfloadplan_span *s,size_t n,
    uint64_t addr,uint64_t size,uint64_t *offset)
{
    uint64_t result=0;
    int found=0;
    if((n&&!s)||!offset||!size||size>UINT64_MAX-addr) return 0;
    for(size_t i=0;i<n;++i) {
        uint64_t delta,v;
        if(addr<s[i].address) continue;
        delta=addr-s[i].address;
        if(delta>s[i].filesz||size>s[i].filesz-delta) continue;
        if(delta>UINT64_MAX-s[i].offset||size>UINT64_MAX-s[i].offset-delta) return 0;
        v=s[i].offset+delta;
        if(found&&v!=result) return 0;
        result=v; found=1;
    }
    if(found) *offset=result;
    return found;
}
/* Compute total page reservation and reject page overlaps or W+X if strict.
 * Strict mode intentionally excludes binaries requiring shared pages. */
static inline int mulib_elfloadplan_extent(const mulib_elfloadplan_span *s,size_t n,
    int strict,uint64_t *start,uint64_t *end)
{
    uint64_t lo=UINT64_MAX,hi=0;
    if((n&&!s)||!start||!end) return 0;
    for(size_t i=0;i<n;++i) {
        if(s[i].page_start>s[i].page_end||s[i].file_page_end>s[i].page_end||
           s[i].file_page_end<s[i].page_start) return 0;
        if(s[i].page_start==s[i].page_end) continue;
        if(strict&&(s[i].flags&3u)==3u) return 0;
        if(strict) for(size_t j=0;j<i;++j)
            if(s[j].page_start<s[j].page_end&&s[i].page_start<s[j].page_end&&
               s[j].page_start<s[i].page_end) return 0;
        if(s[i].page_start<lo) lo=s[i].page_start;
        if(s[i].page_end>hi) hi=s[i].page_end;
    }
    if(lo==UINT64_MAX) return 0;
    *start=lo; *end=hi; return 1;
}

#ifdef __cplusplus
}
#endif
#endif
