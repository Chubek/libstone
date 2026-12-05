#ifndef MULIB_SCRAPE_ENGINE_H
#define MULIB_SCRAPE_ENGINE_H
#include "mulib-scrape-pipeline.h"
typedef int (*mulib_scrape_engine_fetch_fn)(void *,const char *,msk_buf *,unsigned *);
typedef int (*mulib_scrape_engine_policy_fn)(void *,const char *);
typedef struct {mulib_scrape_engine_fetch_fn fetch;mulib_scrape_engine_policy_fn allow;void *user;size_t max_bytes,max_nodes,max_depth,max_output;} mulib_scrape_engine_config;

typedef enum {
    MULIB_SCRAPE_ENGINE_OK=0,
    MULIB_SCRAPE_ENGINE_INVALID,
    MULIB_SCRAPE_ENGINE_DENIED,
    MULIB_SCRAPE_ENGINE_FETCH_FAILED,
    MULIB_SCRAPE_ENGINE_HTTP_ERROR,
    MULIB_SCRAPE_ENGINE_TOO_LARGE,
    MULIB_SCRAPE_ENGINE_PARSE_FAILED,
    MULIB_SCRAPE_ENGINE_PIPELINE_FAILED
} mulib_scrape_engine_result;
typedef struct {mulib_scrape_engine_result result;unsigned status;size_t failed_stage;} mulib_scrape_engine_report;

/* The transport owns redirect, DNS, TLS, content-type and streaming-size
 * enforcement. The engine can only check the returned body after fetch.
 * report, when non-NULL, is set on every path; status is the transport's
 * returned status (zero if fetch was not called), failed_stage is MSK_NPOS
 * unless a specific stage failed. out is unchanged on failure. */
static inline mulib_scrape_engine_result mulib_scrape_engine_run_ex(const mulib_scrape_engine_config *cfg,const char *url,const mulib_scrape_stage *stages,size_t n,msk_buf *out,mulib_scrape_engine_report *report){
    msk_buf body=MSK_ZERO_INIT;mulib_scrape_documentir d=MSK_ZERO_INIT;
    mulib_scrape_engine_report r={MULIB_SCRAPE_ENGINE_INVALID,0,MSK_NPOS};
    if(!cfg||!cfg->fetch||!cfg->allow||!out||(!stages&&n)||!msk_origin(url,NULL,NULL,NULL)||!cfg->max_bytes||!cfg->max_nodes||!cfg->max_depth||cfg->max_depth>4096||!cfg->max_output)goto done;
    for(size_t i=0;i<n;i++)if(!stages[i].run){r.failed_stage=i;goto done;}
    if(!cfg->allow(cfg->user,url)){r.result=MULIB_SCRAPE_ENGINE_DENIED;goto done;}
    if(!cfg->fetch(cfg->user,url,&body,&r.status)){r.result=MULIB_SCRAPE_ENGINE_FETCH_FAILED;goto done;}
    if(r.status<200||r.status>=300){r.result=MULIB_SCRAPE_ENGINE_HTTP_ERROR;goto done;}
    if(body.n>cfg->max_bytes){r.result=MULIB_SCRAPE_ENGINE_TOO_LARGE;goto done;}
    if(!mulib_scrape_ir_parse(&d,body.p,body.n,cfg->max_nodes,cfg->max_depth)){r.result=MULIB_SCRAPE_ENGINE_PARSE_FAILED;goto done;}
    {mulib_scrape_pipeline_context ctx={url,&d,cfg->user};
     if(!mulib_scrape_pipeline_run(&ctx,stages,n,msk_span(body.p,body.n),cfg->max_output,out,&r.failed_stage)){r.result=MULIB_SCRAPE_ENGINE_PIPELINE_FAILED;goto done;}}
    r.result=MULIB_SCRAPE_ENGINE_OK;
done:
    mulib_scrape_ir_free(&d);msk_free(&body);
    if(report)*report=r;
    return r.result;
}
/* Compatibility wrapper: status is written only on complete success. */
static inline int mulib_scrape_engine_run(const mulib_scrape_engine_config *cfg,const char *url,const mulib_scrape_stage *stages,size_t n,msk_buf *out,unsigned *status){
    mulib_scrape_engine_report r;
    if(mulib_scrape_engine_run_ex(cfg,url,stages,n,out,&r)!=MULIB_SCRAPE_ENGINE_OK)return 0;
    if(status)*status=r.status;
    return 1;
}
#endif
