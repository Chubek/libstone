/** @file mulib-linktlsimage.h
 * @brief Initialize caller-owned static TLS images from module templates.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_LINKTLSIMAGE_H
#define MULIB_LINKTLSIMAGE_H
#include "mulib-linktlslayout.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { const unsigned char *data; size_t size; } mulib_linktlsimage_template;
/* Initialize only module extents, leaving TCB and alignment padding alone.
 * Caller supplies validated layout; templates, slots and output disjoint.
 * All checks precede writes, including pairwise module overlap. */
static inline int mulib_linktlsimage_init(unsigned char *block,size_t cap,
    const mulib_linktlslayout_module *m,const mulib_linktlslayout_slot *s,
    const mulib_linktlsimage_template *templates,size_t n)
{
    if((cap&&!block)||(n&&(!m||!s||!templates))) return 0;
    for(size_t i=0;i<n;++i) {
        if(m[i].filesz>m[i].memsz||s[i].offset>cap||m[i].memsz>cap-s[i].offset||
           m[i].filesz>templates[i].size||(m[i].filesz&&!templates[i].data)) return 0;
        if(m[i].memsz) for(size_t j=0;j<i;++j)
            if(m[j].memsz&&s[i].offset<s[j].offset+m[j].memsz&&
               s[j].offset<s[i].offset+m[i].memsz) return 0;
    }
    for(size_t i=0;i<n;++i) if(m[i].memsz) {
        unsigned char *p=block+(size_t)s[i].offset;
        if(m[i].filesz) memcpy(p,templates[i].data,(size_t)m[i].filesz);
        if(m[i].memsz>m[i].filesz) memset(p+(size_t)m[i].filesz,0,(size_t)(m[i].memsz-m[i].filesz));
    }
    return 1;
}

#ifdef __cplusplus
}
#endif
#endif
