/* Exact bounded weighted partial MaxSAT by enumeration.
 * See manual/mulib-maxsat.md. C11, caller-owned buffers.
 */
#ifndef MULIB_MAXSAT_H
#define MULIB_MAXSAT_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline int mulib_maxsat(const int *const *clauses,const size_t *length,const uint32_t *weight,size_t m,size_t vars,uint64_t budget,uint64_t *model,uint64_t *score) {
if(!clauses||!length||!weight||!model||!score||vars>24||m>UINT32_MAX)return -1;uint64_t best=0,choice=0;int found=0;
 for(uint64_t a=0;a<(UINT64_C(1)<<vars);a++){if(!budget--)return 2;uint64_t v=0;int legal=1;for(size_t i=0;i<m;i++){int sat=0;for(size_t j=0;j<length[i];j++){int l=clauses[i][j];if(!l||l==INT_MIN||(size_t)(l<0?-l:l)>vars)return -1;if(((a>>((l<0?-l:l)-1))&1)==(uint64_t)(l>0))sat=1;}if(sat)v+=weight[i];else if(!weight[i])legal=0;}if(legal&&(!found||v>best)){found=1;best=v;choice=a;}}if(!found)return 0;*model=choice;*score=best;return 1;
}
#ifdef __cplusplus
}
#endif
#endif
