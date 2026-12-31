/* Deterministic weighted supplier scorecard with hard eligibility. */
#ifndef MULIB_SUPPLIER_SCORE_H
#define MULIB_SUPPLIER_SCORE_H
#include "detail/mulib-intellimart-core.h"

#define MULIB_SUPPLIER_SCORE_DIM 5
typedef struct {uint64_t id;uint16_t score[MULIB_SUPPLIER_SCORE_DIM];unsigned eligible;} mulib_supplier_score_candidate;
static inline int mulib_supplier_score_value(const mulib_supplier_score_candidate *c,const uint16_t w[MULIB_SUPPLIER_SCORE_DIM],uint64_t *out) {
    if(!c||!w||!out||!c->id||c->eligible>1)return 0;
    uint64_t sum=0,weight=0;
    for(size_t i=0;i<MULIB_SUPPLIER_SCORE_DIM;i++){if(c->score[i]>10000)return 0;sum+=(uint64_t)c->score[i]*w[i];weight+=w[i];}
    if(!weight)return 0;
    *out=sum;return 1;
}
static inline int mulib_supplier_score_choose(const mulib_supplier_score_candidate *c,size_t n,const uint16_t w[MULIB_SUPPLIER_SCORE_DIM],size_t *best,uint64_t *score) {
    if(!c||!best||!score)return 0;
    size_t k=n;uint64_t s=0;
    for(size_t i=0;i<n;i++){
        uint64_t v;if(!mulib_supplier_score_value(c+i,w,&v))return 0;
        for(size_t j=0;j<i;j++)if(c[i].id==c[j].id)return 0;
        if(c[i].eligible&&(k==n||v>s||(v==s&&c[i].id<c[k].id))){k=i;s=v;}
    }
    if(k==n)return 0;
    *best=k;*score=s;return 1;
}
#endif /* MULIB_SUPPLIER_SCORE_H */
