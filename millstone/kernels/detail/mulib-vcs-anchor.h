#ifndef MULIB_VCS_ANCHOR_H
#define MULIB_VCS_ANCHOR_H
#include "../mulib-myers.h"
#include <stdlib.h>
typedef struct { mulib_myers_visit_fn fn; void *ctx; size_t a,b; } mv_anchor_context;
static inline int mv_anchor_visit(void *ctx,unsigned op,size_t a,size_t b){
    mv_anchor_context *c=ctx;return c->fn(c->ctx,op,c->a+a,c->b+b);
}
static inline int mv_anchor_diff(const uint64_t *a,size_t n,const uint64_t *b,size_t m,size_t budget,unsigned rarity,mulib_myers_visit_fn fn,void *ctx){
    if((!a&&n)||(!b&&m)||!fn)return 0;
    mv_anchor_context c={fn,ctx,0,0};size_t left=budget;
    while(c.a<n&&c.b<m){
        size_t ai=n,bi=m;unsigned best=rarity+1;
        for(size_t i=c.a;i<n;i++){
            unsigned ac=0,bc=0;size_t first=m;
            for(size_t k=c.a;k<n;k++){if(!left)return 0;left--;if(a[i]==a[k]&&++ac>rarity)break;}
            if(ac>rarity)continue;
            for(size_t k=c.b;k<m;k++){if(!left)return 0;left--;if(a[i]==b[k]){if(first==m)first=k;if(++bc>rarity)break;}}
            unsigned score=ac>bc?ac:bc;if(bc&&score<best){ai=i;bi=first;best=score;if(best==1)break;}
        }
        if(ai==n)break;
        if(!mulib_myers_diff(a+c.a,ai-c.a,b+c.b,bi-c.b,budget,mv_anchor_visit,&c)||!fn(ctx,MULIB_MYERS_EQUAL,ai,bi))return 0;
        c.a=ai+1;c.b=bi+1;
    }
    return mulib_myers_diff(a?a+c.a:NULL,n-c.a,b?b+c.b:NULL,m-c.b,budget,mv_anchor_visit,&c);
}
#endif
