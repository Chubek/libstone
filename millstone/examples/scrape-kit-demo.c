#include "mulib-scrape-engine.h"
#include "mulib-scrape-repeated.h"
#include "mulib-scrape-template.h"
#include <assert.h>
static int allow(void *ctx,const char *url){(void)ctx;return !strcmp(url,"https://example.test/catalog");}
static int fetch(void *ctx,const char *url,msk_buf *b,unsigned *status){(void)ctx;(void)url;*status=200;return msk_put(b,"<ul><li><b>Book</b><span>12</span></li><li><b>Pen</b><span>3</span></li></ul>");}
static int extract(const mulib_scrape_pipeline_context *ctx,msk_view input,msk_buf *out,void *user){(void)input;(void)user;mulib_scrape_repeat_group group[8];size_t n=0;if(!mulib_scrape_repeated_find(ctx->document,2,group,8,&n)||!n)return 0;size_t roots[8],nr=0;if(!mulib_scrape_repeated_members(ctx->document,&group[0],roots,8,&nr)||nr<2||nr>8)return 0;mulib_scrape_template t={0};if(!mulib_scrape_template_learn(ctx->document,roots,nr,&t))return 0;int ok=msk_put(out,"[");for(size_t i=0;i<nr&&ok;i++)ok=(!i||msk_put(out,","))&&mulib_scrape_template_extract(ctx->document,roots[i],&t,out);ok=ok&&msk_put(out,"]");mulib_scrape_template_free(&t);return ok;}
int main(void){mulib_scrape_engine_config cfg={fetch,allow,NULL,4096,128,16,4096};mulib_scrape_stage stage={"catalog",extract,NULL};msk_buf out={0};unsigned status=0;if(!mulib_scrape_engine_run(&cfg,"https://example.test/catalog",&stage,1,&out,&status))return 1;puts(out.p);msk_free(&out);return 0;}
