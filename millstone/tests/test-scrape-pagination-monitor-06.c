#include <assert.h>
#include <string.h>
#include "mulib-scrape-pagination.h"
#include "mulib-scrape-monitor.h"

typedef struct { const size_t *v; size_t i; } sequence;
static int step(void *ctx,size_t *n){sequence *s=(sequence *)ctx;*n=s->v[s->i++];return 1;}
int main(void){
    const char *html="<a class='fallback' href='/fallback'>f</a>"
        "<link rel='PREV n&#101;XT' href='  ../next?a=1&amp;b=2#top  '>";
    mulib_scrape_documentir d={0};
    assert(mulib_scrape_ir_parse(&d,html,strlen(html),100,20));
    char *u=mulib_scrape_pagination_next(&d,"https://example.org/a/page",".fallback");
    assert(u&&!strcmp(u,"https://example.org/next?a=1&b=2"));
    mulib_scrape_pagination p={0};p.limit=2;
    assert(mulib_scrape_pagination_visit(&p,u));
    assert(!mulib_scrape_pagination_visit(&p,"https://example.org/next?a=1&b=2#other"));
    assert(mulib_scrape_pagination_visit(&p,"https://example.org/z"));
    assert(!mulib_scrape_pagination_visit(&p,"https://example.org/q"));
    free(u);mulib_scrape_pagination_free(&p);
    const size_t zero[]={0,0};sequence s={zero,0};size_t count=99;
    assert(mulib_scrape_pagination_scroll(step,&s,1,1,&count)==2&&count==0);
    s.i=0;assert(mulib_scrape_pagination_scroll(step,&s,2,1,&count)==1&&count==0);
    const size_t down[]={2,1};s.v=down;s.i=0;count=99;
    assert(!mulib_scrape_pagination_scroll(step,&s,2,1,&count)&&count==99);
    mulib_scrape_monitor m={0};mulib_scrape_change c={0};msk_view empty={NULL,0};
    assert(mulib_scrape_monitor_update(&m,empty,&c)==2&&c.revision==1);
    assert(mulib_scrape_monitor_update(&m,empty,&c)==1&&c.revision==1);
    const char bytes[]={'a',0,'b','c'};msk_view v={bytes,sizeof bytes};
    assert(mulib_scrape_monitor_update(&m,v,&c)==2&&c.inserted==4);
    v.p=m.snapshot+1;v.n=2;
    assert(mulib_scrape_monitor_update(&m,v,&c)==2&&c.removed==4&&c.inserted==2);
    assert(!memcmp(m.snapshot,bytes+1,2));
    m.revision=UINT64_MAX;c.prefix=17;
    assert(!mulib_scrape_monitor_update(&m,empty,&c)&&c.prefix==17&&m.len==2);
    assert(mulib_scrape_monitor_update(&m,v=(msk_view){m.snapshot,m.len},&c)==1);
    mulib_scrape_monitor_free(&m);mulib_scrape_ir_free(&d);return 0;
}
