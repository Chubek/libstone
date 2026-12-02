#ifndef MULIB_CRAWL_SCHEDULER_H
#define MULIB_CRAWL_SCHEDULER_H
/* C++ consumers use an opaque scheduler allocated by create/destroy. Compile
 * one C translation unit with MULIB_CRAWL_SCHEDULER_EXTERNAL for linkage. */
#include <stddef.h>
#include <stdint.h>
typedef struct {size_t id;uint64_t token;char *url;unsigned attempts;} mulib_crawl_lease;
typedef struct {size_t queued,active,succeeded,exhausted;} mulib_crawl_scheduler_stats;
#ifdef __cplusplus
extern "C" {
typedef struct mulib_crawl_scheduler mulib_crawl_scheduler;
mulib_crawl_scheduler *mulib_crawl_scheduler_create(size_t,size_t,uint64_t,uint64_t,unsigned);
void mulib_crawl_scheduler_destroy(mulib_crawl_scheduler *);
int mulib_crawl_scheduler_enqueue(mulib_crawl_scheduler *,const char *,uint64_t);
int mulib_crawl_scheduler_take(mulib_crawl_scheduler *,uint64_t,mulib_crawl_lease *);
int mulib_crawl_scheduler_finish(mulib_crawl_scheduler *,const mulib_crawl_lease *,uint64_t,int,uint64_t);
int mulib_crawl_scheduler_inspect(mulib_crawl_scheduler *,uint64_t,mulib_crawl_scheduler_stats *);
void mulib_crawl_lease_free(mulib_crawl_lease *);
}
#else
#include "detail/mulib-scrape-kit.h"
#if defined(MULIB_CRAWL_SCHEDULER_EXTERNAL)
#define MSK_SCHED_API
#else
#define MSK_SCHED_API static inline
#endif
#include <stdatomic.h>
typedef struct {char *url;size_t domain;uint64_t due,lease_until,token;unsigned attempts,state;} mulib_crawl_sched_job;
typedef struct {char *host;uint64_t next;size_t active;} mulib_crawl_sched_domain;
typedef struct mulib_crawl_scheduler {atomic_bool locked;mulib_crawl_sched_job *jobs;mulib_crawl_sched_domain *domains;size_t count,cap,nd,dcap,limit,per_host;uint64_t delay,lease,next_token;unsigned max_attempts;} mulib_crawl_scheduler;
static inline void msk_sched_lock(mulib_crawl_scheduler *s){while(atomic_exchange_explicit(&s->locked,1,memory_order_acquire)){} }
static inline void msk_sched_unlock(mulib_crawl_scheduler *s){atomic_store_explicit(&s->locked,0,memory_order_release);}
static inline uint64_t msk_satadd(uint64_t a,uint64_t b){return UINT64_MAX-a<b?UINT64_MAX:a+b;}
MSK_SCHED_API int mulib_crawl_scheduler_init(mulib_crawl_scheduler *s,size_t limit,size_t per_host,uint64_t delay,uint64_t lease,unsigned max_attempts){if(!s||!limit||limit>1000000||!per_host||!lease||!max_attempts)return 0;memset(s,0,sizeof *s);atomic_init(&s->locked,0);s->limit=limit;s->per_host=per_host;s->delay=delay;s->lease=lease;s->max_attempts=max_attempts;return 1;}
/* Destruction requires all worker calls to have stopped. */
MSK_SCHED_API void mulib_crawl_scheduler_free(mulib_crawl_scheduler *s){if(!s)return;for(size_t i=0;i<s->count;i++)free(s->jobs[i].url);for(size_t i=0;i<s->nd;i++)free(s->domains[i].host);free(s->jobs);free(s->domains);s->jobs=NULL;s->domains=NULL;s->count=s->cap=s->nd=s->dcap=0;}
MSK_SCHED_API void mulib_crawl_lease_free(mulib_crawl_lease *l){if(l){free(l->url);*l=(mulib_crawl_lease){0};}}
/* 1 queued, 2 already seen, 0 invalid/exhausted. Group ports by hostname. */
MSK_SCHED_API int mulib_crawl_scheduler_enqueue(mulib_crawl_scheduler *s,const char *url,uint64_t due){
    if(!s)return 0;
    char *u=msk_resolve(url,url);
    if(!u)return 0;
    msk_view a;
    if(!msk_origin(u,NULL,&a,NULL)){free(u);return 0;}
    size_t hn=a.n;
    if(a.p[0]=='['){
        const char *end=memchr(a.p,']',a.n);
        if(!end){free(u);return 0;}
        hn=(size_t)(end-a.p)+1;
    }else{
        const char *end=memchr(a.p,':',a.n);
        if(end)hn=(size_t)(end-a.p);
    }
    if(!hn){free(u);return 0;}
    char *h=msk_dup(msk_span(a.p,hn));
    if(!h){free(u);return 0;}
    for(size_t i=0;i<hn;i++)h[i]=(char)msk_lower((unsigned char)h[i]);
    msk_sched_lock(s);
    int result=0;
    for(size_t i=0;i<s->count;i++){
        if(!strcmp(s->jobs[i].url,u)){result=2;goto done;}
    }
    if(s->count>=s->limit)goto done;
    mulib_crawl_sched_job *jobs=msk_reserve(s->jobs,&s->cap,s->count+1,sizeof *s->jobs);
    if(!jobs)goto done;
    s->jobs=jobs;
    size_t domain=0;
    while(domain<s->nd&&strcmp(s->domains[domain].host,h))domain++;
    if(domain==s->nd){
        mulib_crawl_sched_domain *domains=msk_reserve(s->domains,&s->dcap,domain+1,sizeof *s->domains);
        if(!domains)goto done;
        s->domains=domains;
        s->domains[s->nd++]=(mulib_crawl_sched_domain){h,0,0};
        h=NULL;
    }
    s->jobs[s->count++]=(mulib_crawl_sched_job){.url=u,.domain=domain,.due=due};
    u=NULL;
    result=1;
done:
    msk_sched_unlock(s);
    free(u);
    free(h);
    return result;
}
/* Expired leases are requeued or terminal; tokens fence late workers. */
static inline void msk_sched_expire(mulib_crawl_scheduler *s,uint64_t now){for(size_t i=0;i<s->count;i++){mulib_crawl_sched_job *j=&s->jobs[i];if(j->state==1&&j->lease_until<=now){s->domains[j->domain].active--;j->state=j->attempts>=s->max_attempts?3:0;j->due=now;j->token=0;}}}
/* Expire leases and obtain a consistent count of each state under the lock. */
MSK_SCHED_API int mulib_crawl_scheduler_inspect(mulib_crawl_scheduler *s,uint64_t now,mulib_crawl_scheduler_stats *out){if(!s||!out)return 0;mulib_crawl_scheduler_stats x={0};msk_sched_lock(s);msk_sched_expire(s,now);for(size_t i=0;i<s->count;i++){switch(s->jobs[i].state){case 0:x.queued++;break;case 1:x.active++;break;case 2:x.succeeded++;break;case 3:x.exhausted++;break;}}msk_sched_unlock(s);*out=x;return 1;}
MSK_SCHED_API int mulib_crawl_scheduler_take(mulib_crawl_scheduler *s,uint64_t now,mulib_crawl_lease *out){if(!s||!out||out->url)return 0;msk_sched_lock(s);msk_sched_expire(s,now);size_t best=MSK_NPOS;for(size_t i=0;i<s->count;i++){mulib_crawl_sched_job *j=&s->jobs[i];mulib_crawl_sched_domain *d=&s->domains[j->domain];if(!j->state&&j->due<=now&&d->next<=now&&d->active<s->per_host&&(best==MSK_NPOS||j->due<s->jobs[best].due))best=i;}int ok=0;if(best!=MSK_NPOS&&s->next_token!=UINT64_MAX&&now!=UINT64_MAX){mulib_crawl_sched_job *j=&s->jobs[best];char *u=msk_dup(msk_v(j->url));if(u){mulib_crawl_sched_domain *d=&s->domains[j->domain];j->state=1;j->attempts++;j->lease_until=msk_satadd(now,s->lease);j->token=++s->next_token;d->active++;d->next=msk_satadd(now,s->delay);*out=(mulib_crawl_lease){best,j->token,u,j->attempts};ok=1;}}msk_sched_unlock(s);return ok;}
MSK_SCHED_API int mulib_crawl_scheduler_finish(mulib_crawl_scheduler *s,const mulib_crawl_lease *l,uint64_t now,int success,uint64_t retry_delay){if(!s||!l)return 0;msk_sched_lock(s);msk_sched_expire(s,now);int ok=0;if(l->id<s->count){mulib_crawl_sched_job *j=&s->jobs[l->id];if(j->state==1&&j->token==l->token){s->domains[j->domain].active--;j->token=0;j->state=success?2:j->attempts>=s->max_attempts?3:0;j->due=msk_satadd(now,retry_delay);ok=1;}}msk_sched_unlock(s);return ok;}
/* Heap lifecycle for consumers that cannot allocate the C atomic-containing type. */
MSK_SCHED_API mulib_crawl_scheduler *mulib_crawl_scheduler_create(size_t limit,size_t per_host,uint64_t delay,uint64_t lease,unsigned attempts){mulib_crawl_scheduler *s=malloc(sizeof *s);if(s&&!mulib_crawl_scheduler_init(s,limit,per_host,delay,lease,attempts)){free(s);s=NULL;}return s;}
MSK_SCHED_API void mulib_crawl_scheduler_destroy(mulib_crawl_scheduler *s){if(s){mulib_crawl_scheduler_free(s);free(s);}}
#undef MSK_SCHED_API
#endif /* C implementation */
#endif
