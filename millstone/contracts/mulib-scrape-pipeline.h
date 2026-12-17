#ifndef MULIB_SCRAPE_PIPELINE_H
#define MULIB_SCRAPE_PIPELINE_H
#include "mulib-scrape-documentir.h"

typedef struct {const char *url;const mulib_scrape_documentir *document;const void *user;} mulib_scrape_pipeline_context;
typedef int (*mulib_scrape_stage_fn)(const mulib_scrape_pipeline_context *,msk_view,msk_buf *,void *);
typedef struct {const char *name;mulib_scrape_stage_fn run;void *user;} mulib_scrape_stage;

/* Input and every intermediate result are bounded by max_output. Callbacks
 * receive borrowed input and must return an independently owned msk_buf. The
 * destination is appended only after all stages succeed; callback side effects
 * cannot be rolled back. failed is set to the stage index on stage failure,
 * and MSK_NPOS for validation/allocation errors or success. */
static inline int mulib_scrape_pipeline_run(const mulib_scrape_pipeline_context *ctx,const mulib_scrape_stage *stages,size_t count,msk_view input,size_t max_output,msk_buf *out,size_t *failed){
    msk_buf a=MSK_ZERO_INIT;
    if(failed)*failed=MSK_NPOS;
    if(!out||(!stages&&count)||(!input.p&&input.n)||!max_output||input.n>max_output)return 0;
    /* Reject incomplete plans before invoking any callback. */
    for(size_t i=0;i<count;i++)if(!stages[i].run){if(failed)*failed=i;return 0;}
    if(!msk_add(&a,input.p,input.n))return 0;
    for(size_t i=0;i<count;i++){
        msk_buf b=MSK_ZERO_INIT;
        if(!stages[i].run(ctx,msk_span(a.p,a.n),&b,stages[i].user)||b.n>max_output||(!b.p&&b.n)){
            if(failed)*failed=i;
            msk_free(&a);msk_free(&b);return 0;
        }
        msk_free(&a);a=b;
    }
    int ok=msk_add(out,a.p,a.n);
    msk_free(&a);return ok;
}
#endif
