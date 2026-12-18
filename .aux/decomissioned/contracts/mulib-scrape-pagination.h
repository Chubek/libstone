/* Bounded pagination discovery and caller-driven scrolling. */
#ifndef MULIB_SCRAPE_PAGINATION_H
#define MULIB_SCRAPE_PAGINATION_H
#include "mulib-scrape-documentir.h"
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {char **seen;size_t count,cap,limit;} mulib_scrape_pagination;
static inline void mulib_scrape_pagination_free(mulib_scrape_pagination *p){
    if(p){for(size_t i=0;i<p->count;i++)free(p->seen[i]);free(p->seen);memset(p,0,sizeof *p);}
}
/* Returns 1 for a new URL; 0 for duplicate, invalid URL, budget or allocation failure. */
static inline int mulib_scrape_pagination_visit(mulib_scrape_pagination *p,const char *url){
    if(!p||!msk_origin(url,NULL,NULL,NULL)||!p->limit||p->count>=p->limit)return 0;
    char *u=msk_resolve(url,url);if(!u)return 0;
    for(size_t i=0;i<p->count;i++)if(!strcmp(p->seen[i],u)){free(u);return 0;}
    char **seen=(char **)msk_reserve(p->seen,&p->cap,p->count+1,sizeof *p->seen);
    if(!seen){free(u);return 0;}
    p->seen=seen;
    p->seen[p->count++]=u;return 1;
}
/* HTML link relation tokens are ASCII case-insensitive, and may be entity encoded. */
static inline int msk_pagination_next_rel(msk_view raw){
    msk_buf b=MSK_ZERO_INIT;
    if(!msk_decode(&b,raw)){msk_free(&b);return 0;}
    size_t i=0;int found=0;
    while(i<b.n){
        while(i<b.n&&msk_ws((unsigned char)b.p[i]))i++;
        size_t a=i;while(i<b.n&&!msk_ws((unsigned char)b.p[i]))i++;
        msk_view word={b.p+a,i-a};
        if(msk_ieq(word,msk_v("next"))){found=1;break;}
    }
    msk_free(&b);return found;
}
/* Caller owns the result and must authorize it separately, including redirects. */
static inline char *mulib_scrape_pagination_next(const mulib_scrape_documentir *d,const char *base,const char *selector){
    if(!d||!base)return NULL;
    for(int pass=0;pass<2;pass++)for(size_t i=1;i<d->count;i++){
        if(d->nodes[i].text)continue;
        if(pass==0?!msk_pagination_next_rel(mulib_scrape_ir_attr_get(d,i,"rel")):(!selector||!mulib_scrape_ir_match(d,i,selector)))continue;
        msk_view href=mulib_scrape_ir_attr_get(d,i,"href");if(!href.n)continue;
        msk_buf b=MSK_ZERO_INIT;if(!msk_decode(&b,href)){msk_free(&b);return NULL;}
        msk_view decoded={b.p,b.n};msk_view trimmed=msk_trim(decoded);
        char *ref=msk_dup(trimmed);msk_free(&b);if(!ref)return NULL;
        if(!*ref){free(ref);continue;}
        char *u=msk_resolve(base,ref);free(ref);if(u)return u;
    }
    return NULL;
}
/* Stable means stable_steps consecutive equal transitions between observations.
 * Returns 1 stable, 2 budget exhausted, 0 failure; count is unchanged on failure. */
typedef int (*mulib_scrape_scroll_fn)(void *,size_t *);
static inline int mulib_scrape_pagination_scroll(mulib_scrape_scroll_fn step,void *ctx,size_t max_steps,size_t stable_steps,size_t *count){
    if(!step||!max_steps||!stable_steps||!count)return 0;
    size_t prev=0,stable=0;
    for(size_t i=0;i<max_steps;i++){
        size_t n=0;if(!step(ctx,&n)||(i&&n<prev))return 0;
        stable=(i&&n==prev)?stable+1:0;prev=n;
        if(stable>=stable_steps){*count=n;return 1;}
    }
    *count=prev;return 2;
}
#ifdef __cplusplus
}
#endif
#endif
