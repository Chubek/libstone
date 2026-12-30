/* Locate differing fixed-width replica digest blocks.
 * Define MULIB_IMPL_ANTIENTROPY in exactly one C translation unit.
 * See manual/mulib-antientropy.md for scope and ownership.
 */
#ifndef MULIB_ANTIENTROPY_H
#define MULIB_ANTIENTROPY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif

int mulib_antientropy_diff(const uint8_t *a,const uint8_t *b,size_t blocks,size_t width,size_t *out,size_t cap,size_t *count);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ANTIENTROPY) && !defined(MULIB_ANTIENTROPY_IMPLEMENTED)
#define MULIB_ANTIENTROPY_IMPLEMENTED
int mulib_antientropy_diff(const uint8_t *a,const uint8_t *b,size_t blocks,size_t width,size_t *out,size_t cap,size_t *count){
    if(!a||!b||!out||!count||!width||blocks>SIZE_MAX/width)return 0;
    size_t n=0;
    for(size_t i=0;i<blocks;i++)if(memcmp(a+i*width,b+i*width,width)){
        if(n==cap)return 0;
        out[n++]=i;
    }
    *count=n;
    return 1;
}
#endif
