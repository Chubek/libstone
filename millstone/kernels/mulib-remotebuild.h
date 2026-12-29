/** @file mulib-remotebuild.h
 * @brief Dependency-aware remote build scheduler with resource reservations and fenced completion.
 * Define MULIB_IMPL_REMOTEBUILD in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_REMOTEBUILD_H
#define MULIB_REMOTEBUILD_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-workerpool.h"
#include "mulib-joblease.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_remotebuild_job {
    mulib_joblease lease; unsigned char toolchain[32],action[32],result[32];
    mulib_resource_amount resources; mulib_worker_reservation reservation; int blocked;
} mulib_remotebuild_job;
typedef struct mulib_remotebuild_edge { size_t job,dependency; } mulib_remotebuild_edge;
typedef struct mulib_remotebuild {
    mulib_remotebuild_job *jobs; mulib_remotebuild_edge *edges; size_t count,capacity,edge_count,edge_capacity;
    mulib_workerpool *pool; uint64_t last_time; int sealed;
} mulib_remotebuild;
typedef struct mulib_remotebuild_dispatch { uint64_t job,worker,epoch,fence,deadline; unsigned char action[32]; } mulib_remotebuild_dispatch;
int mulib_remotebuild_init(mulib_remotebuild *,mulib_workerpool *,size_t jobs,size_t edges);
void mulib_remotebuild_destroy(mulib_remotebuild *);
int mulib_remotebuild_add(mulib_remotebuild *,uint64_t id,const unsigned char toolchain[32],const unsigned char action[32],mulib_resource_amount,uint32_t attempts);
int mulib_remotebuild_dependency(mulib_remotebuild *,uint64_t job,uint64_t prerequisite);
int mulib_remotebuild_seal(mulib_remotebuild *);
int mulib_remotebuild_next(mulib_remotebuild *,uint64_t now,uint64_t lease_ms,mulib_remotebuild_dispatch *);
int mulib_remotebuild_renew(mulib_remotebuild *,const mulib_remotebuild_dispatch *,uint64_t now,uint64_t lease_ms);
int mulib_remotebuild_finish(mulib_remotebuild *,const mulib_remotebuild_dispatch *,uint64_t now,int success,int retry,const unsigned char result[32]);
int mulib_remotebuild_tick(mulib_remotebuild *,uint64_t now,uint64_t worker_ttl);
int mulib_remotebuild_status(const mulib_remotebuild *,size_t *done,size_t *failed,size_t *running);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_REMOTEBUILD) && !defined(MULIB_REMOTEBUILD_IMPLEMENTED)
#define MULIB_REMOTEBUILD_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <stdlib.h>
int mulib_remotebuild_init(mulib_remotebuild *b,mulib_workerpool *p,size_t n,size_t e){
    if(!b||!p||!n||n>SIZE_MAX/sizeof(mulib_remotebuild_job)||e>SIZE_MAX/sizeof(mulib_remotebuild_edge))return -EINVAL;
    memset(b,0,sizeof *b);b->jobs=calloc(n,sizeof *b->jobs);b->edges=calloc(e?e:1,sizeof *b->edges);
    if(!b->jobs||!b->edges){free(b->jobs);free(b->edges);memset(b,0,sizeof *b);return -ENOMEM;}b->capacity=n;b->edge_capacity=e;b->pool=p;return 0;
}
void mulib_remotebuild_destroy(mulib_remotebuild *b){
    if(!b)return;
    for(size_t i=0;i<b->count;++i)if(b->jobs[i].reservation.token)mulib_workerpool_release(b->pool,b->jobs[i].reservation.token);
    free(b->jobs);free(b->edges);memset(b,0,sizeof *b);
}
static size_t mulib_remotebuild_find_(const mulib_remotebuild *b,uint64_t id){for(size_t i=0;i<b->count;++i)if(b->jobs[i].lease.job==id)return i;return b->count;}
int mulib_remotebuild_add(mulib_remotebuild *b,uint64_t id,const unsigned char tc[32],const unsigned char action[32],mulib_resource_amount a,uint32_t attempts){
    if(!b||b->sealed||!id||!tc||!action||!a.slots||!attempts)return -EINVAL;
    if(b->count==b->capacity)return -ENOSPC;
    if(mulib_remotebuild_find_(b,id)<b->count)return -EEXIST;
    mulib_remotebuild_job *j=b->jobs+b->count;mulib_joblease_init(&j->lease,id,attempts);memcpy(j->toolchain,tc,32);memcpy(j->action,action,32);j->resources=a;++b->count;return 0;
}
int mulib_remotebuild_dependency(mulib_remotebuild *b,uint64_t job,uint64_t dep){
    if(!b||b->sealed||job==dep)return -EINVAL;
    size_t x=mulib_remotebuild_find_(b,job),y=mulib_remotebuild_find_(b,dep);if(x==b->count||y==b->count)return -ENOENT;
    for(size_t i=0;i<b->edge_count;++i)if(b->edges[i].job==x&&b->edges[i].dependency==y)return -EEXIST;
    if(b->edge_count==b->edge_capacity)return -ENOSPC;
    b->edges[b->edge_count].job=x;b->edges[b->edge_count++].dependency=y;return 0;
}
int mulib_remotebuild_seal(mulib_remotebuild *b){
    if(!b||b->sealed||!b->count)return -EINVAL;
    size_t n=b->count;size_t *degree=calloc(n,sizeof *degree),*queue=malloc(n*sizeof *queue);
    if(!degree||!queue){free(degree);free(queue);return -ENOMEM;}
    for(size_t i=0;i<b->edge_count;++i)++degree[b->edges[i].job];
    size_t head=0,tail=0;for(size_t i=0;i<n;++i)if(!degree[i])queue[tail++]=i;
    while(head<tail){size_t x=queue[head++];for(size_t i=0;i<b->edge_count;++i)if(b->edges[i].dependency==x&&! --degree[b->edges[i].job])queue[tail++]=b->edges[i].job;}
    free(degree);free(queue);if(tail!=n)return -ELOOP;
    b->sealed=1;return 0;
}
static int mulib_remotebuild_ready_(mulib_remotebuild *b,size_t x){
    if(b->jobs[x].lease.state!=MULIB_LEASE_READY||b->jobs[x].blocked)return 0;
    for(size_t i=0;i<b->edge_count;++i)if(b->edges[i].job==x&&b->jobs[b->edges[i].dependency].lease.state!=MULIB_LEASE_DONE)return 0;
    return 1;
}
static void mulib_remotebuild_propagate_(mulib_remotebuild *b){
    int changed;do{changed=0;for(size_t i=0;i<b->edge_count;++i){mulib_remotebuild_job *a=b->jobs+b->edges[i].job,*d=b->jobs+b->edges[i].dependency;
        if(a->lease.state==MULIB_LEASE_READY&&d->lease.state==MULIB_LEASE_FAILED){a->lease.state=MULIB_LEASE_FAILED;a->blocked=1;changed=1;}}}while(changed);
}
static void mulib_remotebuild_release_(mulib_remotebuild *b,mulib_remotebuild_job *j){
    if(j->reservation.token){(void)mulib_workerpool_release(b->pool,j->reservation.token);memset(&j->reservation,0,sizeof j->reservation);}
}
static int mulib_remotebuild_advance_(mulib_remotebuild *b,uint64_t now){
    if(!b||!b->sealed||now<b->last_time||now<b->pool->last_time)return -EINVAL;
    b->last_time=now;
    for(size_t i=0;i<b->count;++i){mulib_remotebuild_job *j=b->jobs+i;
        if(j->lease.state!=MULIB_LEASE_RUNNING)continue;
        int valid=mulib_workerpool_valid(b->pool,&j->reservation),rc=mulib_joblease_expire(&j->lease,now);
        if(rc<0)return rc;
        if(!rc&&!valid){rc=mulib_joblease_finish(&j->lease,j->reservation.worker,j->lease.fence,now,0,1);if(rc)return rc;}
        if(j->lease.state!=MULIB_LEASE_RUNNING)mulib_remotebuild_release_(b,j);
    }mulib_remotebuild_propagate_(b);return 0;
}
int mulib_remotebuild_tick(mulib_remotebuild *b,uint64_t now,uint64_t ttl){
    if(!b||!b->sealed||!ttl||now<b->last_time||now<b->pool->last_time)return -EINVAL;
    mulib_workerpool_expire(b->pool,now,ttl);return mulib_remotebuild_advance_(b,now);
}
int mulib_remotebuild_next(mulib_remotebuild *b,uint64_t now,uint64_t duration,mulib_remotebuild_dispatch *out){
    if(!out||!duration||duration>UINT64_MAX-now)return -EINVAL;
    int rc=mulib_remotebuild_advance_(b,now);if(rc)return rc;
    for(size_t i=0;i<b->count;++i)if(mulib_remotebuild_ready_(b,i)){
        mulib_remotebuild_job *j=b->jobs+i;rc=mulib_workerpool_reserve(b->pool,j->toolchain,j->resources,&j->reservation);
        if(rc==-EAGAIN||rc==-ENOSPC)continue;
        if(rc)return rc;
        uint64_t fence;rc=mulib_joblease_acquire(&j->lease,j->reservation.worker,now,duration,&fence);
        if(rc){mulib_remotebuild_release_(b,j);return rc;}
        mulib_remotebuild_dispatch d;d.job=j->lease.job;d.worker=j->reservation.worker;d.epoch=j->reservation.epoch;d.fence=fence;d.deadline=j->lease.deadline;memcpy(d.action,j->action,32);*out=d;return 0;
    }return -EAGAIN;
}
static mulib_remotebuild_job *mulib_remotebuild_match_(mulib_remotebuild *b,const mulib_remotebuild_dispatch *d){
    if(!d)return NULL;
    size_t i=mulib_remotebuild_find_(b,d->job);if(i==b->count)return NULL;
    mulib_remotebuild_job *j=b->jobs+i;
    return j->lease.state==MULIB_LEASE_RUNNING&&j->lease.fence==d->fence&&j->reservation.worker==d->worker&&j->reservation.epoch==d->epoch?j:NULL;
}
int mulib_remotebuild_renew(mulib_remotebuild *b,const mulib_remotebuild_dispatch *d,uint64_t now,uint64_t lease){
    int rc=mulib_remotebuild_advance_(b,now);if(rc)return rc;
    mulib_remotebuild_job *j=mulib_remotebuild_match_(b,d);return j?mulib_joblease_renew(&j->lease,d->worker,d->fence,now,lease):-ESTALE;
}
int mulib_remotebuild_finish(mulib_remotebuild *b,const mulib_remotebuild_dispatch *d,uint64_t now,int success,int retry,const unsigned char result[32]){
    if(success&&!result)return -EINVAL;
    int rc=mulib_remotebuild_advance_(b,now);if(rc)return rc;
    mulib_remotebuild_job *j=mulib_remotebuild_match_(b,d);if(!j)return -ESTALE;
    rc=mulib_joblease_finish(&j->lease,d->worker,d->fence,now,success,retry);
    if(!rc){if(success)memcpy(j->result,result,32);mulib_remotebuild_release_(b,j);mulib_remotebuild_propagate_(b);}return rc;
}
int mulib_remotebuild_status(const mulib_remotebuild *b,size_t *done,size_t *failed,size_t *running){
    if(!b||!done||!failed||!running)return -EINVAL;
    *done=*failed=*running=0;for(size_t i=0;i<b->count;++i){switch(b->jobs[i].lease.state){case MULIB_LEASE_DONE:++*done;break;case MULIB_LEASE_FAILED:++*failed;break;case MULIB_LEASE_RUNNING:++*running;break;default:break;}}return 0;
}
#endif
