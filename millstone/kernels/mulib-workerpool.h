/** @file mulib-workerpool.h
 * @brief Worker registration, capability matching, resource reservations and expiry.
 * Define MULIB_IMPL_WORKERPOOL in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_WORKERPOOL_H
#define MULIB_WORKERPOOL_H
#include <stddef.h>
#include <stdint.h>
#include "mulib-resourcebudget.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_worker { uint64_t id, epoch, seen; unsigned char toolchain[32]; mulib_resourcebudget budget; int online; } mulib_worker;
typedef struct mulib_worker_reservation { uint64_t token, worker, epoch; mulib_resource_amount amount; } mulib_worker_reservation;
typedef struct mulib_workerpool { mulib_worker *workers; mulib_worker_reservation *reservations; size_t workers_count,reservation_count; uint64_t serial,last_time; } mulib_workerpool;
int mulib_workerpool_init(mulib_workerpool *,size_t workers,size_t reservations);
void mulib_workerpool_destroy(mulib_workerpool *);
int mulib_workerpool_register(mulib_workerpool *,uint64_t id,const unsigned char toolchain[32],mulib_resource_amount,uint64_t now,uint64_t *epoch);
int mulib_workerpool_heartbeat(mulib_workerpool *,uint64_t id,uint64_t epoch,uint64_t now);
size_t mulib_workerpool_expire(mulib_workerpool *,uint64_t now,uint64_t ttl);
int mulib_workerpool_reserve(mulib_workerpool *,const unsigned char toolchain[32],mulib_resource_amount,mulib_worker_reservation *);
int mulib_workerpool_release(mulib_workerpool *,uint64_t token);
int mulib_workerpool_valid(const mulib_workerpool *,const mulib_worker_reservation *);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WORKERPOOL) && !defined(MULIB_WORKERPOOL_IMPLEMENTED)
#define MULIB_WORKERPOOL_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <stdlib.h>
int mulib_workerpool_init(mulib_workerpool *p,size_t n,size_t r) {
    if (!p || !n || !r || n>SIZE_MAX/sizeof(mulib_worker) || r>SIZE_MAX/sizeof(mulib_worker_reservation)) return -EINVAL;
    memset(p,0,sizeof *p); p->workers=calloc(n,sizeof *p->workers); p->reservations=calloc(r,sizeof *p->reservations);
    if (!p->workers || !p->reservations) { free(p->workers); free(p->reservations); memset(p,0,sizeof *p); return -ENOMEM; }
    p->workers_count=n; p->reservation_count=r; return 0;
}
void mulib_workerpool_destroy(mulib_workerpool *p) { if (p) { free(p->workers); free(p->reservations); memset(p,0,sizeof *p); } }
static mulib_worker *mulib_workerpool_find_(const mulib_workerpool *p,uint64_t id) {
    if (!p || !id) return NULL;
    for (size_t i=0;i<p->workers_count;++i) if (p->workers[i].id==id) return p->workers+i;
    return NULL;
}
static void mulib_workerpool_revoke_(mulib_workerpool *p,mulib_worker *w) {
    for (size_t i=0;i<p->reservation_count;++i) if (p->reservations[i].worker==w->id && p->reservations[i].epoch==w->epoch) memset(p->reservations+i,0,sizeof *p->reservations);
    w->online=0; memset(&w->budget.used,0,sizeof w->budget.used);
}
int mulib_workerpool_register(mulib_workerpool *p,uint64_t id,const unsigned char tc[32],mulib_resource_amount a,uint64_t now,uint64_t *epoch) {
    if (!p || !id || !tc || !a.slots || !epoch || now<p->last_time) return -EINVAL;
    mulib_worker *w=mulib_workerpool_find_(p,id);
    if (w && w->online) return -EEXIST;
    if (!w) for (size_t i=0;i<p->workers_count;++i) if (!p->workers[i].online) { w=p->workers+i; break; }
    if (!w) return -ENOSPC;
    if (p->serial==UINT64_MAX) return -EOVERFLOW;
    w->id=id; w->epoch=++p->serial; w->seen=now; w->online=1; memcpy(w->toolchain,tc,32);
    mulib_resourcebudget_init(&w->budget,a); p->last_time=now; *epoch=w->epoch; return 0;
}
int mulib_workerpool_heartbeat(mulib_workerpool *p,uint64_t id,uint64_t e,uint64_t now) {
    if (!p || now<p->last_time) return -EINVAL;
    mulib_worker *w=mulib_workerpool_find_(p,id);
    if (!w || !w->online || w->epoch!=e) return -ESTALE;
    w->seen=now; p->last_time=now; return 0;
}
size_t mulib_workerpool_expire(mulib_workerpool *p,uint64_t now,uint64_t ttl) {
    if (!p || !ttl || now<p->last_time) return 0;
    p->last_time=now; size_t n=0;
    for (size_t i=0;i<p->workers_count;++i) if (p->workers[i].online && now-p->workers[i].seen>=ttl) { mulib_workerpool_revoke_(p,p->workers+i); ++n; }
    return n;
}
int mulib_workerpool_reserve(mulib_workerpool *p,const unsigned char tc[32],mulib_resource_amount a,mulib_worker_reservation *out) {
    if (!p || !tc || !a.slots || !out) return -EINVAL;
    mulib_worker *best=NULL; size_t j=0;
    for (;j<p->reservation_count && p->reservations[j].token;++j) {}
    if (j==p->reservation_count) return -ENOSPC;
    for (size_t i=0;i<p->workers_count;++i) {
        mulib_worker *w=p->workers+i;
        if (w->online && !memcmp(tc,w->toolchain,32) && mulib_resourcebudget_fits(&w->budget,a) &&
            (!best || w->budget.limit.slots-w->budget.used.slots>best->budget.limit.slots-best->budget.used.slots)) best=w;
    }
    if (!best) return -EAGAIN;
    if (p->serial==UINT64_MAX) return -EOVERFLOW;
    int rc=mulib_resourcebudget_take(&best->budget,a); if (rc) return rc;
    mulib_worker_reservation *r=p->reservations+j; r->token=++p->serial; r->worker=best->id; r->epoch=best->epoch; r->amount=a; *out=*r; return 0;
}
int mulib_workerpool_valid(const mulib_workerpool *p,const mulib_worker_reservation *r) {
    if (!p || !r || !r->token) return 0;
    for (size_t i=0;i<p->reservation_count;++i) { const mulib_worker_reservation *a=p->reservations+i;
        if (a->token==r->token && a->worker==r->worker && a->epoch==r->epoch &&
            a->amount.slots==r->amount.slots && a->amount.memory==r->amount.memory && a->amount.scratch==r->amount.scratch) return 1; }
    return 0;
}
int mulib_workerpool_release(mulib_workerpool *p,uint64_t token) {
    if (!p || !token) return -EINVAL;
    for (size_t i=0;i<p->reservation_count;++i) if (p->reservations[i].token==token) {
        mulib_worker_reservation *r=p->reservations+i; mulib_worker *w=mulib_workerpool_find_(p,r->worker);
        if (!w || !w->online || w->epoch!=r->epoch) return -ESTALE;
        int rc=mulib_resourcebudget_release(&w->budget,r->amount); if (!rc) memset(r,0,sizeof *r); return rc;
    }
    return -ESTALE;
}
#endif
