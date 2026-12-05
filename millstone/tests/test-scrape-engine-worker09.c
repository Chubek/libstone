#include <assert.h>
#include <string.h>
#include "mulib-scrape-engine.h"

typedef struct {int allowed, fetched, calls, fail; unsigned code; const char *html;} fixture;
static int allow(void *p,const char *url){fixture *f=p;(void)url;return f->allowed;}
static int fetch(void *p,const char *url,msk_buf *b,unsigned *code){fixture *f=p;(void)url;f->fetched++;*code=f->code;return msk_put(b,f->html)&&!f->fail;}
static int text(const mulib_scrape_pipeline_context *ctx,msk_view in,msk_buf *out,void *p){fixture *f=p;f->calls++;assert(ctx&&ctx->document&&in.n);return mulib_scrape_ir_text(ctx->document,0,out);}
static int partial(const mulib_scrape_pipeline_context *ctx,msk_view in,msk_buf *out,void *p){(void)ctx;(void)in;(void)p;assert(msk_put(out,"partial"));return 0;}
static int expand(const mulib_scrape_pipeline_context *ctx,msk_view in,msk_buf *out,void *p){(void)ctx;(void)in;(void)p;return msk_put(out,"0123456789");}
int main(void){
 fixture f={1,0,0,0,200,"<p>Hello</p>"};
 mulib_scrape_engine_config c={fetch,allow,&f,100,100,10,100};
 mulib_scrape_stage stages[]={{"text",text,&f},{"fail",partial,0}};
 msk_buf out={0};mulib_scrape_engine_report r;unsigned status=777;
 assert(msk_put(&out,"prefix:"));
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,1,&out,&r)==MULIB_SCRAPE_ENGINE_OK);
 assert(!strcmp(out.p,"prefix:Hello")&&r.status==200&&r.failed_stage==MSK_NPOS);
 size_t saved=out.n;
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,2,&out,&r)==MULIB_SCRAPE_ENGINE_PIPELINE_FAILED);
 assert(r.failed_stage==1&&out.n==saved);
 assert(!mulib_scrape_engine_run(&c,"https://example.test/",stages,2,&out,&status)&&status==777);
 f.allowed=0;int fetched=f.fetched;
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,1,&out,&r)==MULIB_SCRAPE_ENGINE_DENIED&&f.fetched==fetched&&r.status==0);
 f.allowed=1;f.code=404;
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,1,&out,&r)==MULIB_SCRAPE_ENGINE_HTTP_ERROR&&r.status==404);
 f.code=200;f.fail=1;
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,1,&out,&r)==MULIB_SCRAPE_ENGINE_FETCH_FAILED&&r.status==200);
 f.fail=0;c.max_bytes=3;
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,1,&out,&r)==MULIB_SCRAPE_ENGINE_TOO_LARGE);
 c.max_bytes=100;f.html="<p a='";
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,1,&out,&r)==MULIB_SCRAPE_ENGINE_PARSE_FAILED);
 f.html="<p>Hello</p>";fetched=f.fetched;stages[1].run=0;
 assert(mulib_scrape_engine_run_ex(&c,"https://example.test/",stages,2,&out,&r)==MULIB_SCRAPE_ENGINE_INVALID&&r.failed_stage==1&&f.fetched==fetched);
 int calls=f.calls;size_t failed=0;
 assert(!mulib_scrape_pipeline_run(0,stages,2,msk_v("x"),10,&out,&failed)&&failed==1&&f.calls==calls);
 stages[0].run=expand;
 assert(!mulib_scrape_pipeline_run(0,stages,1,msk_v("x"),9,&out,&failed)&&failed==0&&out.n==saved);
 assert(mulib_scrape_pipeline_run(0,0,0,(msk_view){out.p,out.n},100,&out,&failed)&&failed==MSK_NPOS);
 assert(out.n==saved*2&&!memcmp(out.p,out.p+saved,saved));
 msk_free(&out);return 0;
}
