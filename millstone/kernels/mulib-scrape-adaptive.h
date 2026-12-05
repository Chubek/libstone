#ifndef MULIB_SCRAPE_ADAPTIVE_H
#define MULIB_SCRAPE_ADAPTIVE_H
#include "mulib-scrape-fingerprint.h"
/* Return 1 unique, 0 none/error, -1 ambiguous; never silently resolve ties.
 * selector is an optional scoring hint, not a filter. A competitor within
 * margin (inclusive) is ambiguous. Outputs are changed only on success. */
static inline int mulib_scrape_adaptive_find(const mulib_scrape_documentir *d,const mulib_scrape_fingerprint *target,const char *selector,double threshold,double margin,size_t *node,double *score){
    if(!d||!target||!node||(d->count&&!d->nodes)||!isfinite(threshold)||!isfinite(margin)||threshold<0||threshold>1||margin<0||margin>1)return 0;
    double best=-1,second=-1;size_t bid=MSK_NPOS;
    for(size_t i=1;i<d->count;i++){
        if(d->nodes[i].text)continue;
        mulib_scrape_fingerprint f;if(!mulib_scrape_fingerprint_make(d,i,&f))return 0;
        double s=mulib_scrape_fingerprint_similarity(*target,f);
        if(selector&&mulib_scrape_ir_match(d,i,selector))s=fmin(1.,s+.08);
        if(s>best){second=best;best=s;bid=i;}else if(s>second)second=s;
    }
    if(bid==MSK_NPOS||best<threshold)return 0;
    if(second>=0&&best-second<=margin)return -1;
    *node=bid;if(score)*score=best;return 1;
}
#endif
