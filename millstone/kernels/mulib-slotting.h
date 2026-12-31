/* Demand-ranked greedy warehouse slot assignment with dimensional and load constraints. */
#ifndef MULIB_SLOTTING_H
#define MULIB_SLOTTING_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t id,demand,weight;uint32_t width,height,depth;} mulib_slotting_item;
typedef struct {uint64_t id,distance,max_weight;uint32_t width,height,depth;} mulib_slotting_slot;
static inline int mulib_slotting_plan(const mulib_slotting_item *a,size_t n,const mulib_slotting_slot *s,size_t m,size_t *assignment,uint8_t *used,size_t *rank) {
    if(!a||!s||!assignment||!used||!rank||n>m)return 0;
    for(size_t i=0;i<n;i++){
        if(!a[i].id||!a[i].width||!a[i].height||!a[i].depth)return 0;
        for(size_t j=0;j<i;j++)if(a[i].id==a[j].id)return 0;
        size_t j=i;
        while(j&&(a[rank[j-1]].demand<a[i].demand||(a[rank[j-1]].demand==a[i].demand&&a[rank[j-1]].id>a[i].id))){rank[j]=rank[j-1];j--;}
        rank[j]=i;
    }
    for(size_t i=0;i<m;i++){
        if(!s[i].id)return 0;
        for(size_t j=0;j<i;j++)if(s[i].id==s[j].id)return 0;
    }
    memset(used,0,m);
    for(size_t i=0;i<n;i++){
        size_t k=rank[i],best=m;
        for(size_t j=0;j<m;j++)if(!used[j]&&a[k].weight<=s[j].max_weight&&a[k].width<=s[j].width&&a[k].height<=s[j].height&&a[k].depth<=s[j].depth&&(best==m||s[j].distance<s[best].distance||(s[j].distance==s[best].distance&&s[j].id<s[best].id)))best=j;
        if(best==m)return 0;
        assignment[k]=best;used[best]=1;
    }
    return 1;
}
#endif /* MULIB_SLOTTING_H */
