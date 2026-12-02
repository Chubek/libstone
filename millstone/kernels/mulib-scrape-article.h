#ifndef MULIB_SCRAPE_ARTICLE_H
#define MULIB_SCRAPE_ARTICLE_H
#include "mulib-scrape-documentir.h"

/* Check the complete ancestry: ir_text(root) cannot see hidden ancestors. */
static inline int msk_article_visible(const mulib_scrape_documentir *d,size_t id) {
    for(;id!=MSK_NPOS;id=d->nodes[id].parent)
        if(msk_ir_hidden(d,id))return 0;
    return 1;
}

/* Rank visible content containers by cleaned text, visible paragraph count and
 * link density. Appends on success. chosen is zero for the document fallback.
 * This is a heuristic, not a boilerplate-removal or HTML rendering algorithm. */
static inline int mulib_scrape_article_extract(const mulib_scrape_documentir *d,msk_buf *out,size_t *chosen) {
    if(!d||!out||!d->count)return 0;
    double best=-1;size_t bid=0;msk_buf result=MSK_ZERO_INIT;
    for(size_t i=1;i<d->count;i++) {
        msk_view tag=mulib_scrape_ir_tag(d,i);
        int semantic=msk_ieq(tag,msk_v("article"))||msk_ieq(tag,msk_v("main"));
        if((!semantic&&!msk_ieq(tag,msk_v("section"))&&!msk_ieq(tag,msk_v("div"))&&!msk_ieq(tag,msk_v("body")))||!msk_article_visible(d,i))continue;
        msk_buf t=MSK_ZERO_INIT;
        if(!mulib_scrape_ir_text(d,i,&t))goto fail;
        size_t links=0,paras=0;
        for(size_t j=i+1;j<d->count;j++) {
            size_t p=d->nodes[j].parent;int hidden=0,in_link=0;
            while(p!=MSK_NPOS&&p!=i) {
                if(msk_ir_hidden(d,p))hidden=1;
                if(msk_ieq(mulib_scrape_ir_tag(d,p),msk_v("a")))in_link=1;
                p=d->nodes[p].parent;
            }
            if(p!=i)break; /* Parsed IR is in preorder. */
            if(hidden||msk_ir_hidden(d,j))continue;
            msk_view jt=mulib_scrape_ir_tag(d,j);
            if(msk_ieq(jt,msk_v("p")))paras++;
            if(!in_link&&msk_ieq(jt,msk_v("a"))) {
                msk_buf a=MSK_ZERO_INIT;
                if(!mulib_scrape_ir_text(d,j,&a)){msk_free(&a);msk_free(&t);goto fail;}
                if(a.n>SIZE_MAX-links)links=SIZE_MAX;else links+=a.n;
                msk_free(&a);
            }
        }
        double density=t.n?(double)links/(double)t.n:0.;
        if(density>1.)density=1.;
        double score=(double)t.n*(1.-density)+30.*(double)paras+(semantic?150.:0.);
        if(score>best&&t.n){best=score;bid=i;msk_free(&result);result=t;}
        else msk_free(&t);
    }
    if(best<0&&!mulib_scrape_ir_text(d,0,&result))goto fail;
    if(!msk_add(out,result.p,result.n))goto fail;
    if(chosen)*chosen=bid;
    msk_free(&result);return 1;
fail:
    msk_free(&result);return 0;
}
#endif
