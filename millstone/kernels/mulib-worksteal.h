/** @file mulib-worksteal.h
 * @brief Thread-safe bounded worker deques: local LIFO and remote FIFO with round-robin victims.
 * Define MULIB_IMPL_WORKSTEAL in exactly one C translation unit.
 * See manual/remotecc-kernels.md for contracts and composition.
 */
#ifndef MULIB_WORKSTEAL_H
#define MULIB_WORKSTEAL_H
#include <stddef.h>
#include <stdint.h>
#include <pthread.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct mulib_worksteal { pthread_mutex_t lock; uint64_t *items; size_t *head,*count; size_t workers,capacity; } mulib_worksteal;
int mulib_worksteal_init(mulib_worksteal *,size_t workers,size_t capacity_per_worker);
void mulib_worksteal_destroy(mulib_worksteal *);
int mulib_worksteal_push(mulib_worksteal *,size_t worker,uint64_t job);
int mulib_worksteal_take(mulib_worksteal *,size_t worker,uint64_t *job,size_t *from);
size_t mulib_worksteal_count(mulib_worksteal *,size_t worker);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_WORKSTEAL) && !defined(MULIB_WORKSTEAL_IMPLEMENTED)
#define MULIB_WORKSTEAL_IMPLEMENTED
#include <errno.h>
#include <string.h>
#include <stdlib.h>
int mulib_worksteal_init(mulib_worksteal *q,size_t n,size_t cap) {
    if (!q || !n || !cap || n>SIZE_MAX/sizeof(size_t) || n>SIZE_MAX/sizeof(uint64_t)/cap) return -EINVAL;
    memset(q,0,sizeof *q);
    q->items=calloc(n*cap,sizeof *q->items); q->head=calloc(n,sizeof *q->head); q->count=calloc(n,sizeof *q->count);
    if (!q->items || !q->head || !q->count) { free(q->items); free(q->head); free(q->count); memset(q,0,sizeof *q); return -ENOMEM; }
    int rc=pthread_mutex_init(&q->lock,NULL);
    if (rc) { free(q->items); free(q->head); free(q->count); memset(q,0,sizeof *q); return -rc; }
    q->workers=n; q->capacity=cap; return 0;
}
void mulib_worksteal_destroy(mulib_worksteal *q) {
    if (!q || !q->workers) return;
    pthread_mutex_destroy(&q->lock); free(q->items); free(q->head); free(q->count); memset(q,0,sizeof *q);
}
int mulib_worksteal_push(mulib_worksteal *q,size_t w,uint64_t job) {
    if (!q || w>=q->workers || !job) return -EINVAL;
    int rc=pthread_mutex_lock(&q->lock); if (rc) return -rc;
    if (q->count[w]==q->capacity) rc=ENOSPC;
    else { q->items[w*q->capacity+(q->head[w]+q->count[w])%q->capacity]=job; ++q->count[w]; }
    pthread_mutex_unlock(&q->lock); return -rc;
}
int mulib_worksteal_take(mulib_worksteal *q,size_t w,uint64_t *job,size_t *from) {
    if (!q || w>=q->workers || !job || !from) return -EINVAL;
    int rc=pthread_mutex_lock(&q->lock); if (rc) return -rc;
    size_t v=w;
    for (size_t i=0;i<q->workers;++i) {
        if (q->count[v]) {
            size_t pos=q->head[v];
            if (v==w) pos=(pos+q->count[v]-1)%q->capacity;
            else q->head[v]=(pos+1)%q->capacity;
            *job=q->items[v*q->capacity+pos]; *from=v; --q->count[v];
            pthread_mutex_unlock(&q->lock); return 0;
        }
        v=(v+1)%q->workers;
    }
    pthread_mutex_unlock(&q->lock); return -EAGAIN;
}
size_t mulib_worksteal_count(mulib_worksteal *q,size_t w) {
    if (!q || w>=q->workers || pthread_mutex_lock(&q->lock)) return 0;
    size_t n=q->count[w]; pthread_mutex_unlock(&q->lock); return n;
}
#endif
