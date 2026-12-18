#ifndef MULIB_CRAWL_PERSISTENCE_H
#define MULIB_CRAWL_PERSISTENCE_H
/* For C++ callers, compile one C translation unit with both
 * MULIB_CRAWL_SCHEDULER_EXTERNAL and MULIB_CRAWL_PERSISTENCE_EXTERNAL. */
#include "mulib-crawl-scheduler.h"
#include "detail/mulib-scrape-kit.h"
#ifdef __cplusplus
extern "C" {
int mulib_crawl_persistence_encode(mulib_crawl_scheduler *,msk_buf *);
int mulib_crawl_persistence_decode(mulib_crawl_scheduler *,msk_view,uint64_t);
int mulib_crawl_persistence_write(mulib_crawl_scheduler *,FILE *);
int mulib_crawl_persistence_read(mulib_crawl_scheduler *,FILE *,uint64_t);
}
#else
#include "mulib-scrape-provenance.h"
#if defined(MULIB_CRAWL_PERSISTENCE_EXTERNAL)
#define MSK_PERSIST_API
#else
#define MSK_PERSIST_API static inline
#endif
static inline int msk_p64(msk_buf *b,uint64_t v){char p[8];for(unsigned i=0;i<8;i++)p[i]=(char)(v>>(i*8));return msk_add(b,p,8);}
static inline int msk_g64(msk_view v,size_t *p,uint64_t *x){if(*p>v.n||v.n-*p<8)return 0;*x=0;for(unsigned i=0;i<8;i++)*x|=(uint64_t)(unsigned char)v.p[(*p)++]<<(i*8);return 1;}
/* Snapshot under scheduler lock. Active jobs are stored as leases, recovered as retries. */
MSK_PERSIST_API int mulib_crawl_persistence_encode(mulib_crawl_scheduler *s,msk_buf *out){if(!s||!out)return 0;msk_buf b={0};msk_sched_lock(s);int ok=msk_put(&b,"MULCRAW1")&&msk_p64(&b,s->limit)&&msk_p64(&b,s->per_host)&&msk_p64(&b,s->delay)&&msk_p64(&b,s->lease)&&msk_p64(&b,s->max_attempts)&&msk_p64(&b,s->next_token)&&msk_p64(&b,s->count)&&msk_p64(&b,s->nd);for(size_t i=0;i<s->nd&&ok;i++){size_t n=strlen(s->domains[i].host);ok=msk_p64(&b,n)&&msk_add(&b,s->domains[i].host,n)&&msk_p64(&b,s->domains[i].next);}for(size_t i=0;i<s->count&&ok;i++){mulib_crawl_sched_job *j=&s->jobs[i];size_t n=strlen(j->url);ok=msk_p64(&b,n)&&msk_add(&b,j->url,n)&&msk_p64(&b,j->domain)&&msk_p64(&b,j->due)&&msk_p64(&b,j->lease_until)&&msk_p64(&b,j->attempts)&&msk_p64(&b,j->state);}msk_sched_unlock(s);unsigned char h[32];ok=ok&&mulib_scrape_sha256((msk_view){b.p,b.n},h)&&msk_add(&b,(const char*)h,32)&&msk_add(out,b.p,b.n);msk_free(&b);return ok;}
/* Replace initialized scheduler only while workers are stopped. Verify before mutation. */
MSK_PERSIST_API int mulib_crawl_persistence_decode(mulib_crawl_scheduler *s,msk_view v,uint64_t now){if(!s||!v.p||v.n<104||v.n>=MSK_MAX_BYTES||memcmp(v.p,"MULCRAW1",8))return 0;unsigned char h[32];v.n-=32;if(!mulib_scrape_sha256(v,h)||memcmp(h,v.p+v.n,32))return 0;size_t p=8;uint64_t limit,hosts,delay,lease,attempts,token,n,nd;if(!msk_g64(v,&p,&limit)||!msk_g64(v,&p,&hosts)||!msk_g64(v,&p,&delay)||!msk_g64(v,&p,&lease)||!msk_g64(v,&p,&attempts)||!msk_g64(v,&p,&token)||!msk_g64(v,&p,&n)||!msk_g64(v,&p,&nd)||limit>1000000||n>limit||nd>n||hosts>SIZE_MAX||attempts>UINT_MAX)return 0;mulib_crawl_scheduler t;if(!mulib_crawl_scheduler_init(&t,(size_t)limit,(size_t)hosts,delay,lease,(unsigned)attempts))return 0;/* Never reuse a token already issued by the destination scheduler. */t.next_token=token>s->next_token?token:s->next_token;char **names=nd?calloc((size_t)nd,sizeof *names):NULL;uint64_t *times=nd?calloc((size_t)nd,sizeof *times):NULL;if(nd&&(!names||!times))goto fail;for(size_t i=0;i<nd;i++){uint64_t z;if(!msk_g64(v,&p,&z)||!z||z>8192||z>v.n-p||memchr(v.p+p,0,(size_t)z))goto fail;names[i]=msk_dup((msk_view){v.p+p,(size_t)z});if(!names[i])goto fail;p+=(size_t)z;if(!msk_g64(v,&p,&times[i]))goto fail;for(size_t j=0;j<i;j++)if(!strcmp(names[i],names[j]))goto fail;}for(size_t i=0;i<n;i++){uint64_t z,d,due,until,a,st;if(!msk_g64(v,&p,&z)||!z||z>8192||z>v.n-p||memchr(v.p+p,0,(size_t)z))goto fail;char *url=msk_dup((msk_view){v.p+p,(size_t)z});if(!url)goto fail;p+=(size_t)z;int ok=msk_g64(v,&p,&d)&&msk_g64(v,&p,&due)&&msk_g64(v,&p,&until)&&msk_g64(v,&p,&a)&&msk_g64(v,&p,&st)&&d<nd&&a<=attempts&&st<=3&&(!st||a)&&!(st==0&&a>=attempts)&&mulib_crawl_scheduler_enqueue(&t,url,due)==1;free(url);if(!ok)goto fail;mulib_crawl_sched_job *j=&t.jobs[i];if(strcmp(t.domains[j->domain].host,names[d]))goto fail;j->attempts=(unsigned)a;j->state=st==1?(a>=attempts?3:0):(unsigned)st;j->due=st==1?now:due;(void)until;}if(p!=v.n||t.nd!=nd)goto fail;for(size_t i=0;i<t.nd;i++){size_t k=0;while(k<nd&&strcmp(t.domains[i].host,names[k]))k++;if(k==nd)goto fail;t.domains[i].next=times[k];}for(size_t i=0;i<nd;i++)free(names[i]);free(names);free(times);mulib_crawl_scheduler_free(s);/* atomic objects are not copied */s->jobs=t.jobs;s->domains=t.domains;s->count=t.count;s->cap=t.cap;s->nd=t.nd;s->dcap=t.dcap;s->limit=t.limit;s->per_host=t.per_host;s->delay=t.delay;s->lease=t.lease;s->next_token=t.next_token;s->max_attempts=t.max_attempts;atomic_store(&s->locked,0);return 1;fail:if(names)for(size_t i=0;i<nd;i++)free(names[i]);free(names);free(times);mulib_crawl_scheduler_free(&t);return 0;}
/* FILE APIs let host choose secure temporary file, fsync and atomic rename policy. */
MSK_PERSIST_API int mulib_crawl_persistence_write(mulib_crawl_scheduler *s,FILE *f){if(!f)return 0;msk_buf b={0};int ok=mulib_crawl_persistence_encode(s,&b)&&fwrite(b.p,1,b.n,f)==b.n&&fflush(f)==0;msk_free(&b);return ok;}
MSK_PERSIST_API int mulib_crawl_persistence_read(mulib_crawl_scheduler *s,FILE *f,uint64_t now){if(!f)return 0;msk_buf b={0};char p[8192];size_t n;while((n=fread(p,1,sizeof p,f))!=0)if(!msk_add(&b,p,n)){msk_free(&b);return 0;}int ok=!ferror(f)&&mulib_crawl_persistence_decode(s,(msk_view){b.p,b.n},now);msk_free(&b);return ok;}
#undef MSK_PERSIST_API
#endif /* C implementation */
#endif
