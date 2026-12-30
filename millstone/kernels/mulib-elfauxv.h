/** @file mulib-elfauxv.h
 * @brief Parse bounded native-word Linux startup stack and auxiliary vector.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ELFAUXV_H
#define MULIB_ELFAUXV_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { const uintptr_t *argv,*envp,*auxv; size_t argc,envc,auxc; } mulib_elfauxv;
/* Input is a caller-bounded, already accessible array of machine words.
 * Argument and environment pointers are opaque, never dereferenced.
 * Requires NULL separators and AT_NULL pair. */
static inline int mulib_elfauxv_stack(const uintptr_t *words,size_t n,mulib_elfauxv *out)
{
    mulib_elfauxv x;
    size_t i,begin;
    if(!words||!out||n<5||words[0]>n-2) return 0;
    x.argc=(size_t)words[0]; x.argv=words+1;
    for(i=1;i<=x.argc;++i) if(!words[i]) return 0;
    if(words[i++]) return 0;
    begin=i;
    while(i<n&&words[i]) ++i;
    if(i==n) return 0;
    x.envp=words+begin; x.envc=i-begin; ++i;
    x.auxv=words+i; begin=i;
    while(n-i>=2) {
        if(words[i]==0) {
            x.auxc=(i-begin)/2; *out=x; return 1;
        }
        i+=2;
    }
    return 0;
}
static inline int mulib_elfauxv_find(const mulib_elfauxv *a,uintptr_t tag,uintptr_t *out)
{
    if(!a||!a->auxv||!tag||!out||a->auxc>SIZE_MAX/2) return 0;
    for(size_t i=0;i<a->auxc;++i) if(a->auxv[2*i]==tag) { *out=a->auxv[2*i+1]; return 1; }
    return 0;
}

#ifdef __cplusplus
}
#endif
#endif
