/** @file mulib-asmbranchplan.h
 * @brief Monotonic short-to-long branch relaxation with aligned fragments.
 * Bounded static-inline C11 API; see manual/assembler-linker-loader.md. */
#ifndef MULIB_ASMBRANCHPLAN_H
#define MULIB_ASMBRANCHPLAN_H
#include "mulib-binalign.h"
#include "mulib-branchrange.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t align, short_size, long_size;
    size_t target; /* SIZE_MAX for fixed fragment; n for end of image */
    unsigned short_bits,long_bits,shift; /* signed scaled displacement */
} mulib_asmbranchplan_fragment;
typedef struct { uint64_t address,size; int expanded; } mulib_asmbranchplan_slot;
static inline int mulib_asmbranchplan_fits(uint64_t from,uint64_t to,unsigned bits,unsigned shift)
{
    /* Reject arithmetic wrap across the full address space. */
    if((to>=from&&to-from>INT64_MAX)||(to<from&&from-to>(UINT64_C(1)<<63))) return 0;
    return mulib_branchrange_fits(from,to,bits,shift);
}
/* Branch displacement is measured from end of branch fragment. Fixed
 * fragments have short_size bytes. Targets are fragment starts/end.
 * Starts with all short; expansions are irreversible. Terminates after
 * at most n expansion passes plus a final check. Alignments can make the
 * solution conservative. Outputs may be incomplete on invalid range. */
static inline int mulib_asmbranchplan_run(const mulib_asmbranchplan_fragment *f,size_t n,
    uint64_t base,mulib_asmbranchplan_slot *s,uint64_t *end)
{
    uint64_t at;
    if((n&&(!f||!s))||!end) return 0;
    for(size_t i=0;i<n;++i) {
        if(!f[i].align||(f[i].align&(f[i].align-1))) return 0;
        if(f[i].target!=SIZE_MAX&&(f[i].target>n||!f[i].short_size||
           f[i].long_size<f[i].short_size||!f[i].short_bits||f[i].short_bits>64||
           f[i].long_bits<f[i].short_bits||f[i].long_bits>64||f[i].shift>=64)) return 0;
    }
    for(size_t i=0;i<n;++i) s[i].expanded=0;
    for(;;) {
        int changed=0,invalid=0;
        at=base;
        for(size_t i=0;i<n;++i) {
            if(!mulib_binalign_up(at,f[i].align,&s[i].address)) return 0;
            s[i].size=s[i].expanded?f[i].long_size:f[i].short_size;
            if(s[i].size>UINT64_MAX-s[i].address) return 0;
            at=s[i].address+s[i].size;
        }
        for(size_t i=0;i<n;++i) if(f[i].target!=SIZE_MAX) {
            uint64_t to=f[i].target==n?at:s[f[i].target].address;
            if(!mulib_asmbranchplan_fits(s[i].address+s[i].size,to,
                s[i].expanded?f[i].long_bits:f[i].short_bits,f[i].shift)) {
                if(s[i].expanded) invalid=1;
                else { s[i].expanded=1; changed=1; }
            }
        }
        if(!changed) { if(invalid) return 0; *end=at; return 1; }
    }
}

#ifdef __cplusplus
}
#endif
#endif
