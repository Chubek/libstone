#ifndef MULIB_SCRAPE_REPEATED_H
#define MULIB_SCRAPE_REPEATED_H
#include "mulib-scrape-fingerprint.h"

typedef struct {size_t parent,first,count;uint64_t tag,shape;} mulib_scrape_repeat_group;

/* The same tag/ordered immediate-element shape used by fingerprint_make, without
 * extracting descendant text for every sibling comparison. Hashes can collide. */
static inline void msk_repeat_shape(const mulib_scrape_documentir *d,size_t id,
                                    uint64_t *tag,uint64_t *shape) {
    *tag=msk_fp_fold(mulib_scrape_ir_tag(d,id));
    *shape=UINT64_C(14695981039346656037);
    for(size_t i=d->nodes[id].first;i!=MSK_NPOS;i=d->nodes[i].next)
        if(!d->nodes[i].text) {
            *shape^=msk_fp_fold(mulib_scrape_ir_tag(d,i));
            *shape*=UINT64_C(1099511628211);
        }
}

/* Groups need not be adjacent. Outputs are in first-sibling order; total is
 * the full count even when cap is smaller. Requires an unmodified parsed IR. */
static inline int mulib_scrape_repeated_find(const mulib_scrape_documentir *d,size_t min_count,mulib_scrape_repeat_group *out,size_t cap,size_t *total) {
    if(!d||!total||min_count<2||(!out&&cap))return 0;
    size_t n=0;
    for(size_t p=0;p<d->count;p++) {
        for(size_t a=d->nodes[p].first;a!=MSK_NPOS;a=d->nodes[a].next) {
            if(d->nodes[a].text)continue;
            uint64_t tag,shape;msk_repeat_shape(d,a,&tag,&shape);
            size_t count=0;int earlier=0;
            for(size_t b=d->nodes[p].first;b!=MSK_NPOS;b=d->nodes[b].next) {
                if(d->nodes[b].text)continue;
                uint64_t bt,bs;msk_repeat_shape(d,b,&bt,&bs);
                if(tag==bt&&shape==bs) {
                    if(b==a) { count++; continue; }
                    if(!count) { earlier=1;break; }
                    count++;
                }
            }
            if(!earlier&&count>=min_count) {
                if(n<cap) { mulib_scrape_repeat_group g={p,a,count,tag,shape};out[n]=g; }
                n++;
            }
        }
    }
    *total=n;return 1;
}
static inline int mulib_scrape_repeated_members(const mulib_scrape_documentir *d,const mulib_scrape_repeat_group *g,size_t *out,size_t cap,size_t *total) {
    if(!d||!g||g->parent>=d->count||!total||(!out&&cap))return 0;
    size_t n=0;
    for(size_t i=d->nodes[g->parent].first;i!=MSK_NPOS;i=d->nodes[i].next) {
        if(d->nodes[i].text)continue;
        uint64_t tag,shape;msk_repeat_shape(d,i,&tag,&shape);
        if(tag==g->tag&&shape==g->shape) { if(n<cap)out[n]=i;n++; }
    }
    *total=n;return 1;
}
#endif
