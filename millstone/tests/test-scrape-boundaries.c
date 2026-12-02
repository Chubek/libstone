#include <assert.h>
#include "mulib-scrape-adaptive.h"
#include "mulib-scrape-grid.h"
#include "mulib-crawl-persistence.h"
#include "mulib-scrape-validate.h"
#include "mulib-scrape-pagination.h"
static uint32_t rng=0xabc123u;
static uint32_t next(void){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;}
int main(void){
 mulib_scrape_documentir d={0};const char *s="<ul><li class='x'>A</li><li class='x'>A</li></ul>";assert(mulib_scrape_ir_parse(&d,s,strlen(s),64,16));mulib_scrape_fingerprint f;assert(mulib_scrape_fingerprint_make(&d,2,&f));size_t id=999;assert(mulib_scrape_adaptive_find(&d,&f,"li",.5,.01,&id,NULL)==-1&&id==999);assert(!mulib_scrape_ir_parse(&d,"\xc0\xaf",2,64,16));assert(!mulib_scrape_ir_parse(&d,"a\0b",3,64,16));
 const char *table="<table><tr><td colspan='99999999999999999999999999999'>x</td></tr></table>";assert(mulib_scrape_ir_parse(&d,table,strlen(table),64,16));mulib_scrape_grid g={0};assert(!mulib_scrape_grid_extract(&d,1,1,2,&g));
 for(size_t t=0;t<5000;t++){char buf[256];size_t n=next()%sizeof buf;const char chars[]="<>/=\"'&; abcdef0123-!\n";for(size_t i=0;i<n;i++)buf[i]=chars[next()%(sizeof chars-1)];if(mulib_scrape_ir_parse(&d,buf,n,512,32)){msk_buf out={0};assert(mulib_scrape_ir_text(&d,0,&out));msk_free(&out);assert(mulib_scrape_ir_json(&d,&out));msk_free(&out);}}mulib_scrape_ir_free(&d);
 const char *refs[]={"../x","./x","/x","?k=2","#frag","//other.test/x","https://other.test/x","javascript:alert(1)","https://u@other.test/"};const char *expected[]={"https://example.test/x","https://example.test/a/x","https://example.test/x","https://example.test/a/b?k=2","https://example.test/a/b?q=1","https://other.test/x","https://other.test/x",NULL,NULL};for(size_t i=0;i<sizeof refs/sizeof *refs;i++){char *u=msk_resolve("https://example.test/a/b?q=1",refs[i]);assert((u&&expected[i]&&!strcmp(u,expected[i]))||(!u&&!expected[i]));free(u);}
 mulib_crawl_scheduler a,b;assert(mulib_crawl_scheduler_init(&a,8,2,0,10,2));assert(mulib_crawl_scheduler_init(&b,8,2,0,10,2));assert(mulib_crawl_scheduler_enqueue(&a,"https://example.test/",0)==1);msk_buf snap={0};assert(mulib_crawl_persistence_encode(&a,&snap));for(size_t i=0;i<snap.n;i++)assert(!mulib_crawl_persistence_decode(&b,(msk_view){snap.p,i},0));for(size_t i=0;i<snap.n;i++){snap.p[i]^=1;assert(!mulib_crawl_persistence_decode(&b,(msk_view){snap.p,snap.n},0));snap.p[i]^=1;}assert(mulib_crawl_persistence_decode(&b,(msk_view){snap.p,snap.n},0));msk_free(&snap);mulib_crawl_scheduler_free(&a);mulib_crawl_scheduler_free(&b);puts("Boundary tests passed (5,000 deterministic malformed HTML inputs)");return 0;}
