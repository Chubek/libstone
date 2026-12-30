/** @file mulib-elfrelrapply.h
 * @brief Apply decoded RELR targets to a bounded runtime image.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFRELRAPPLY_H
#define MULIB_ELFRELRAPPLY_H
#include "mulib-elfrelr.h"
#include "mulib-bincursor.h"
#ifdef __cplusplus
extern "C" {
#endif

/* offsets must be sorted, unique, word aligned virtual addresses. Image
 * corresponds to virtual origin (before load bias). All bounds validated
 * before writing. RELR arithmetic wraps to the target word width. */
static inline int mulib_elfrelrapply_offsets(unsigned char *p,size_t n,uint64_t origin,
    uint64_t bias,unsigned width,int be,const uint64_t *offsets,size_t count)
{
    if((n&&!p)||(count&&!offsets)||(width!=4&&width!=8)||(be!=0&&be!=1)) return 0;
    for(size_t i=0;i<count;++i) {
        uint64_t off=offsets[i];
        if(off%width||off<origin||off-origin>n||width>n-(size_t)(off-origin)||
           (i&&off<=offsets[i-1])||(width==4&&off>UINT32_MAX)) return 0;
    }
    for(size_t i=0;i<count;++i) {
        size_t off=(size_t)(offsets[i]-origin);
        mulib_bincursor c={p,n,off};
        uint64_t v=0;
        if(!mulib_bincursor_read(&c,width,be,&v)) return 0;
        v+=bias;
        for(unsigned j=0;j<width;++j) p[off+(be?width-1-j:j)]=(unsigned char)(v>>(8*j));
    }
    return 1;
}
/* caller scratch receives decoded target offsets; no image changes on failure */
static inline int mulib_elfrelrapply_words(unsigned char *p,size_t n,uint64_t origin,uint64_t bias,
    unsigned width,int be,const uint64_t *words,size_t count,uint64_t *scratch,size_t cap)
{
    size_t used;
    if(!count) return mulib_elfrelrapply_offsets(p,n,origin,bias,width,be,NULL,0);
    return mulib_elfrelr_decode(words,count,width,scratch,cap,&used)&&
           mulib_elfrelrapply_offsets(p,n,origin,bias,width,be,scratch,used);
}

#ifdef __cplusplus
}
#endif
#endif
