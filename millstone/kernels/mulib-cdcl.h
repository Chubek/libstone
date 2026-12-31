/* Bounded SAT solving with exhaustive bounded assignment search.
 * See manual/mulib-cdcl.md. C11, caller-owned buffers.
 */
#ifndef MULIB_CDCL_H
#define MULIB_CDCL_H
#include "detail/mulib-distro-core.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {const int *lits;size_t n;} mulib_cdcl_clause;
static inline int mulib_cdcl_propagate(const mulib_cdcl_clause *c,size_t m,size_t n,int8_t *a){
 int changed;do{changed=0;for(size_t i=0;i<m;i++){size_t unknown=0;int last=0,sat=0;for(size_t j=0;j<c[i].n;j++){int l=c[i].lits[j];if(!l||l==INT_MIN||(size_t)(l<0?-l:l)>n)return -1;int8_t v=a[(size_t)(l<0?-l:l)-1];if(!v){unknown++;last=l;}else if((v>0)==(l>0))sat=1;}if(!sat){if(!unknown)return 0;if(unknown==1){a[(size_t)(last<0?-last:last)-1]=last>0?1:-1;changed=1;}}}}while(changed);return 1;
}
static inline int mulib_cdcl_solve(const mulib_cdcl_clause *c,size_t m,size_t n,uint64_t budget,int8_t *model){
 if(!c||!model||n>24)return -1;
 uint64_t limit=UINT64_C(1)<<n;for(uint64_t a=0;a<limit;a++){if(!budget--)return 2;for(size_t j=0;j<n;j++)model[j]=(a>>j&1)?1:-1;int r=mulib_cdcl_propagate(c,m,n,model);if(r!=0)return r;}return 0;
}
#ifdef __cplusplus
}
#endif
#endif
