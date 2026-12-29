/** @file mulib-joblease.h
 * @brief Fenced, caller-clocked job leases and bounded attempts.
 * Define MULIB_IMPL_JOBLEASE in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_JOBLEASE_H
#define MULIB_JOBLEASE_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef enum { MULIB_LEASE_READY, MULIB_LEASE_RUNNING, MULIB_LEASE_DONE, MULIB_LEASE_FAILED } mulib_joblease_state;
typedef struct mulib_joblease { uint64_t job, worker, fence, deadline, last_time; uint32_t attempts, max_attempts; mulib_joblease_state state; } mulib_joblease;
int mulib_joblease_init(mulib_joblease *, uint64_t job, uint32_t max_attempts);
int mulib_joblease_expire(mulib_joblease *, uint64_t now);
int mulib_joblease_acquire(mulib_joblease *, uint64_t worker, uint64_t now, uint64_t duration, uint64_t *fence);
int mulib_joblease_renew(mulib_joblease *, uint64_t worker, uint64_t fence, uint64_t now, uint64_t duration);
int mulib_joblease_finish(mulib_joblease *, uint64_t worker, uint64_t fence, uint64_t now, int success, int retry);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_JOBLEASE) && !defined(MULIB_JOBLEASE_IMPLEMENTED)
#define MULIB_JOBLEASE_IMPLEMENTED
#include <errno.h>
#include <string.h>

int mulib_joblease_init(mulib_joblease *l,uint64_t job,uint32_t attempts) {
    if (!l || !job || !attempts) return -EINVAL;
    memset(l,0,sizeof *l); l->job=job; l->max_attempts=attempts; return 0;
}
static void mulib_joblease_retry_(mulib_joblease *l) {
    l->state=l->attempts<l->max_attempts ? MULIB_LEASE_READY : MULIB_LEASE_FAILED;
    l->worker=0; l->deadline=0;
}
int mulib_joblease_expire(mulib_joblease *l,uint64_t now) {
    if (!l || !l->job || now<l->last_time) return -EINVAL;
    l->last_time=now;
    if (l->state!=MULIB_LEASE_RUNNING || now<l->deadline) return 0;
    mulib_joblease_retry_(l); return 1;
}
int mulib_joblease_acquire(mulib_joblease *l,uint64_t worker,uint64_t now,uint64_t duration,uint64_t *fence) {
    if (!worker || !fence || !duration || duration>UINT64_MAX-now) return -EINVAL;
    int rc=mulib_joblease_expire(l,now); if (rc<0) return rc;
    if (l->state!=MULIB_LEASE_READY) return -EBUSY;
    if (l->fence==UINT64_MAX) return -EOVERFLOW;
    l->state=MULIB_LEASE_RUNNING; l->worker=worker; l->deadline=now+duration;
    ++l->attempts; *fence=++l->fence; return 0;
}
static int mulib_joblease_check_(mulib_joblease *l,uint64_t w,uint64_t f,uint64_t t) {
    int rc=mulib_joblease_expire(l,t); if (rc<0) return rc;
    return l->state==MULIB_LEASE_RUNNING && l->worker==w && l->fence==f ? 0 : -ESTALE;
}
int mulib_joblease_renew(mulib_joblease *l,uint64_t w,uint64_t f,uint64_t now,uint64_t duration) {
    if (!duration || duration>UINT64_MAX-now) return -EINVAL;
    int rc=mulib_joblease_check_(l,w,f,now); if (rc) return rc;
    if (now+duration<l->deadline) return -EINVAL;
    l->deadline=now+duration; return 0;
}
int mulib_joblease_finish(mulib_joblease *l,uint64_t w,uint64_t f,uint64_t t,int success,int retry) {
    int rc=mulib_joblease_check_(l,w,f,t); if (rc) return rc;
    if (!success && retry) mulib_joblease_retry_(l);
    else { l->state=success?MULIB_LEASE_DONE:MULIB_LEASE_FAILED; l->worker=0; l->deadline=0; }
    return 0;
}
#endif
