/* Shelf-facing geometry, load and overlap validation. */
#ifndef MULIB_PLANOGRAM_H
#define MULIB_PLANOGRAM_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t id;uint32_t width,height,depth;uint64_t max_load;} mulib_planogram_shelf;
typedef struct {uint64_t sku,shelf;uint32_t x,width,height,depth,facings;uint64_t weight_per_facing;} mulib_planogram_placement;
static inline int mulib_planogram_validate(const mulib_planogram_shelf *s,size_t n,const mulib_planogram_placement *p,size_t m) {
    if((!s&&n)||(!p&&m))return 0;
    for(size_t i=0;i<n;i++){
        if(!s[i].id||!s[i].width||!s[i].height||!s[i].depth)return 0;
        for(size_t j=0;j<i;j++)if(s[i].id==s[j].id)return 0;
    }
    for(size_t i=0;i<m;i++){
        size_t k=0;while(k<n&&s[k].id!=p[i].shelf)k++;
        uint64_t width=(uint64_t)p[i].width*p[i].facings;
        if(k==n||!p[i].sku||!width||!p[i].height||!p[i].depth||p[i].x>s[k].width||width>s[k].width-p[i].x||p[i].height>s[k].height||p[i].depth>s[k].depth)return 0;
        for(size_t j=0;j<i;j++)if(p[j].shelf==p[i].shelf&&p[i].x<(uint64_t)p[j].x+(uint64_t)p[j].width*p[j].facings&&p[j].x<(uint64_t)p[i].x+width)return 0;
    }
    for(size_t i=0;i<n;i++){
        uint64_t load=0,w;
        for(size_t j=0;j<m;j++)if(p[j].shelf==s[i].id&&(!mulib_im_mul(p[j].weight_per_facing,p[j].facings,&w)||!mulib_im_add(load,w,&load)))return 0;
        if(load>s[i].max_load)return 0;
    }
    return 1;
}
#endif /* MULIB_PLANOGRAM_H */
