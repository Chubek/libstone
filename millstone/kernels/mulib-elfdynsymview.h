/** @file mulib-elfdynsymview.h
 * @brief Decode dynamic symbols without ELF section headers.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFDYNSYMVIEW_H
#define MULIB_ELFDYNSYMVIEW_H
#include "mulib-elfdyntab.h"
#include "mulib-elf.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Decode a raw ELF32/64 symbol table record. Extended section index is
 * intentionally rejected because the companion table is not supplied. */
static inline int mulib_elfdynsymview_get(const unsigned char *p,size_t n,
    unsigned bits,int be,size_t index,mulib_elf_symbol_t *out)
{
    uint64_t name,value=0,size=0,info,other,sh;
    size_t step=bits==32?16:24;
    if(!p||!out||(bits!=32&&bits!=64)||(be!=0&&be!=1)||index>=n/step) return 0;
    mulib_bincursor c={p,n,index*step};
    if(!mulib_bincursor_read(&c,4,be,&name)) return 0;
    if(bits==32 && (!mulib_bincursor_read(&c,4,be,&value)||
                    !mulib_bincursor_read(&c,4,be,&size))) return 0;
    if(!mulib_bincursor_read(&c,1,be,&info)||!mulib_bincursor_read(&c,1,be,&other)||
       !mulib_bincursor_read(&c,2,be,&sh)||sh==65535) return 0;
    if(bits==64 && (!mulib_bincursor_read(&c,8,be,&value)||
                    !mulib_bincursor_read(&c,8,be,&size))) return 0;
    out->name=(uint32_t)name; out->section_index=(uint32_t)sh;
    out->value=value; out->size=size; out->info=(unsigned char)info; out->other=(unsigned char)other;
    return 1;
}
/* Match a symbol name; caller determines binding, version and visibility. */
static inline int mulib_elfdynsymview_name(const unsigned char *str,size_t n,
    const mulib_elf_symbol_t *sym,const char *name)
{
    const char *s; size_t z;
    return sym&&name&&mulib_elfdyntab_string(str,n,sym->name,&s,&z)&&
        strlen(name)==z&&!memcmp(s,name,z);
}

#ifdef __cplusplus
}
#endif
#endif
