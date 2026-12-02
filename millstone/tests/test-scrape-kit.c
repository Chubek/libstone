#include <assert.h>
#include "mulib-scrape-engine.h"
#include "mulib-scrape-adaptive.h"
#include "mulib-scrape-template.h"
#include "mulib-scrape-article.h"
#include "mulib-scrape-grid.h"
#include "mulib-scrape-microdata.h"
#include "mulib-scrape-rdfa.h"
#include "mulib-scrape-pagination.h"
#include "mulib-scrape-monitor.h"
#include "mulib-scrape-validate.h"
#include "mulib-crawl-persistence.h"
#include "mulib-scrape-federated.h"
static const char html[]="<main><article id='story'><p>Hello &amp; goodbye.</p><p>More news.</p></article><ul><li class='card'><b>Alpha</b><i>10</i></li><li class='card'><b>Beta</b><i>20</i></li></ul><table><tr><th rowspan='2'>A</th><th>B</th></tr><tr><td>C</td></tr></table><div itemscope itemtype='https://schema.org/Product'><meta itemprop='name' content='Book'><span itemprop='price'>12</span></div><div about='https://example.org/a' vocab='https://schema.org/' typeof='Thing'><span property='name'>Foo</span></div><a rel='next' href='../page2?q=1&amp;x=2'>Next</a><script>if(a<b)alert(1)</script></main>";
static size_t find(const mulib_scrape_documentir *d,const char *s){for(size_t i=1;i<d->count;i++)if(mulib_scrape_ir_match(d,i,s))return i;return MSK_NPOS;}
static int emit(void *ctx,msk_view sub,msk_view pred,msk_view val,size_t id,int res){size_t *n=ctx;assert(sub.n&&pred.n&&val.n&&id);(void)res;(*n)++;return 1;}
static int allow(void *x,const char *url){(void)x;return !strcmp(url,"https://example.org/a");}
static int fetch(void *x,const char *url,msk_buf *b,unsigned *code){(void)x;(void)url;*code=200;return msk_put(b,html);}
static int stage(const mulib_scrape_pipeline_context *c,msk_view v,msk_buf *b,void *user){(void)v;(void)user;return mulib_scrape_ir_text(c->document,find(c->document,"#story"),b);}
static int failstage(const mulib_scrape_pipeline_context *c,msk_view v,msk_buf *b,void *user){(void)c;(void)v;(void)user;return msk_put(b,"partial")&&0;}
static int scroll(void *ctx,size_t *n){size_t *i=ctx;*n=*i<2?++*i:2;return 1;}
static int provider(void *ctx,const char *q,mulib_scrape_federated_results *r){assert(!strcmp(q,"book"));double w=*(double*)ctx;return mulib_scrape_federated_add(r,"https://example.org/a#x","Book",w,1);}
static int no_provider(void *ctx,const char *q,mulib_scrape_federated_results *r){(void)ctx;(void)q;(void)r;return 0;}
#if !defined(__STDC_NO_THREADS__)
typedef struct {mulib_crawl_scheduler *s;atomic_uint *done;} worker_ctx;
static int worker(void *arg){worker_ctx *w=arg;mulib_crawl_lease l={0};while(mulib_crawl_scheduler_take(w->s,100,&l)){assert(mulib_crawl_scheduler_finish(w->s,&l,100,1,0));atomic_fetch_add(w->done,1);mulib_crawl_lease_free(&l);}return 0;}
#endif
int main(void){
 mulib_scrape_documentir d={0};assert(mulib_scrape_ir_parse(&d,html,strlen(html),1000,64));assert(d.count>30);size_t story=find(&d,"article#story");assert(story!=MSK_NPOS);msk_buf b={0};assert(mulib_scrape_ir_text(&d,story,&b));assert(!strcmp(b.p,"Hello & goodbye. More news."));msk_free(&b);assert(mulib_scrape_ir_json(&d,&b)&&strstr(b.p,"\"attributes\""));msk_free(&b);
 size_t old=d.count;assert(!mulib_scrape_ir_parse(&d,"<a x='",6,100,10)&&d.count==old);assert(!mulib_scrape_ir_parse(&d,html,strlen(html),2,64)&&d.count==old);
 mulib_scrape_fingerprint fp;assert(mulib_scrape_fingerprint_make(&d,story,&fp));size_t match;double score;assert(mulib_scrape_adaptive_find(&d,&fp,"article",.7,.02,&match,&score)==1&&match==story);assert(score>.9);
 mulib_scrape_repeat_group groups[16];size_t ng;assert(mulib_scrape_repeated_find(&d,2,groups,16,&ng));size_t gi=0;while(gi<ng&&groups[gi].parent!=find(&d,"ul"))gi++;assert(gi<ng);size_t roots[4],nr;assert(mulib_scrape_repeated_members(&d,&groups[gi],roots,4,&nr)&&nr==2);mulib_scrape_template t={0};assert(mulib_scrape_template_learn(&d,roots,nr,&t)&&t.count==2);assert(mulib_scrape_template_extract(&d,roots[1],&t,&b)&&!strcmp(b.p,"[\"Beta\",\"20\"]"));msk_free(&b);mulib_scrape_template_free(&t);
 assert(mulib_scrape_article_extract(&d,&b,&match)&&strstr(b.p,"Hello"));msk_free(&b);
 mulib_scrape_grid g={0};assert(mulib_scrape_grid_extract(&d,find(&d,"table"),10,10,&g));assert(g.rows==2&&g.cols==2&&!strcmp(g.cells[2],"A")&&!strcmp(g.cells[3],"C"));assert(mulib_scrape_grid_csv(&g,&b)&&!strcmp(b.p,"\"A\",\"B\"\r\n\"A\",\"C\"\r\n"));msk_free(&b);mulib_scrape_grid_free(&g);
 size_t statements=0;assert(mulib_scrape_microdata_extract(&d,emit,&statements)&&statements==3);statements=0;assert(mulib_scrape_rdfa_extract(&d,"https://example.org/",emit,&statements)&&statements==2);
 char *url=mulib_scrape_pagination_next(&d,"https://example.org/folder/page1",NULL);assert(url&&!strcmp(url,"https://example.org/page2?q=1&x=2"));mulib_scrape_pagination pg={.limit=3};assert(mulib_scrape_pagination_visit(&pg,url));assert(!mulib_scrape_pagination_visit(&pg,url));free(url);mulib_scrape_pagination_free(&pg);size_t k=0,records=0;assert(mulib_scrape_pagination_scroll(scroll,&k,5,2,&records)==1&&records==2);
 mulib_scrape_engine_config cfg={fetch,allow,NULL,4096,1000,64,4096};mulib_scrape_stage st={"story",stage,NULL};unsigned code;assert(mulib_scrape_engine_run(&cfg,"https://example.org/a",&st,1,&b,&code)&&code==200&&strstr(b.p,"Hello"));size_t before=b.n;st.run=failstage;assert(!mulib_scrape_engine_run(&cfg,"https://example.org/a",&st,1,&b,&code)&&b.n==before);assert(!mulib_scrape_engine_run(&cfg,"https://other.example/a",&st,1,&b,&code));msk_free(&b);
 mulib_scrape_monitor m={0};mulib_scrape_change change;assert(mulib_scrape_monitor_update(&m,msk_v("abc"),&change)==2);assert(mulib_scrape_monitor_update(&m,msk_v("axc"),&change)==2&&change.prefix==1&&change.suffix==1&&change.removed==1&&change.inserted==1);assert(mulib_scrape_monitor_update(&m,msk_v("axc"),&change)==1);mulib_scrape_monitor_free(&m);
 unsigned char digest[32];static const unsigned char expected[]={0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad};assert(mulib_scrape_sha256(msk_v("abc"),digest)&&!memcmp(digest,expected,32));mulib_scrape_provenance proof;msk_view doc=msk_v("price: 12");assert(mulib_scrape_provenance_make(doc,7,2,msk_v("price"),msk_v("rule"),NULL,&proof));mulib_scrape_field_spec spec={"price",MULIB_SCRAPE_V_INTEGER,1,1,8,0,100};mulib_scrape_field_value v={"price","12","rule",&proof,NULL};assert(mulib_scrape_validate_fields(&spec,1,&v,1,doc,NULL)==MULIB_SCRAPE_VALID);v.value="13";assert(mulib_scrape_validate_fields(&spec,1,&v,1,doc,NULL)==MULIB_SCRAPE_INVALID_EVIDENCE);
 mulib_crawl_scheduler s,restored;assert(mulib_crawl_scheduler_init(&s,20,1,5,10,3));assert(mulib_crawl_scheduler_init(&restored,1,1,0,1,1));assert(mulib_crawl_scheduler_enqueue(&s,"https://example.org/a",0)==1);assert(mulib_crawl_scheduler_enqueue(&s,"https://example.org/a#anchor",0)==2);assert(mulib_crawl_scheduler_enqueue(&s,"https://example.org/b",0)==1);assert(mulib_crawl_scheduler_enqueue(&s,"https://other.org/a",0)==1);mulib_crawl_lease l={0},l2={0};assert(mulib_crawl_scheduler_take(&s,0,&l)&&l.id==0);assert(mulib_crawl_scheduler_take(&s,0,&l2)&&l2.id==2);assert(mulib_crawl_scheduler_finish(&s,&l2,0,1,0));mulib_crawl_lease_free(&l2);assert(!mulib_crawl_scheduler_take(&s,4,&l2));assert(mulib_crawl_scheduler_take(&s,11,&l2)&&l2.id==1);assert(!mulib_crawl_scheduler_finish(&s,&l,11,1,0));mulib_crawl_lease_free(&l);assert(mulib_crawl_persistence_encode(&s,&b));assert(mulib_crawl_persistence_decode(&restored,(msk_view){b.p,b.n},12)&&restored.count==3&&restored.jobs[1].state==0);b.p[20]^=1;assert(!mulib_crawl_persistence_decode(&restored,(msk_view){b.p,b.n},12)&&restored.count==3);b.p[20]^=1;FILE *f=tmpfile();assert(f&&mulib_crawl_persistence_write(&s,f));rewind(f);assert(mulib_crawl_persistence_read(&restored,f,12));fclose(f);msk_free(&b);mulib_crawl_lease_free(&l2);mulib_crawl_scheduler_free(&s);mulib_crawl_scheduler_free(&restored);
#if !defined(__STDC_NO_THREADS__)
 assert(mulib_crawl_scheduler_init(&s,128,128,0,10,2));for(size_t i=0;i<100;i++){char u[80];snprintf(u,sizeof u,"https://example.org/%zu",i);assert(mulib_crawl_scheduler_enqueue(&s,u,0)==1);}atomic_uint done;atomic_init(&done,0);worker_ctx wc={&s,&done};thrd_t threads[4];for(size_t i=0;i<4;i++)assert(thrd_create(&threads[i],worker,&wc)==thrd_success);for(size_t i=0;i<4;i++)assert(thrd_join(threads[i],NULL)==thrd_success);assert(atomic_load(&done)==100);mulib_crawl_scheduler_free(&s);
#endif
 double a=1,bw=2;mulib_scrape_federated_provider providers[]={{provider,&a,1},{provider,&bw,1},{no_provider,NULL,1}};mulib_scrape_federated_results results={0};uint64_t bad;assert(mulib_scrape_federated_run(providers,3,"book",3,10,10,&results,&bad)&&bad==4&&results.count==1&&results.hits[0].providers==3&&results.hits[0].score==2);mulib_scrape_federated_free(&results);mulib_scrape_ir_free(&d);puts("18-kernel integration tests passed");return 0;
}
