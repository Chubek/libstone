/* Track pending outgoing record references with explicit acknowledgment.
 * Define MULIB_IMPL_OUTBOX in exactly one C translation unit.
 * See manual/mulib-outbox.md for scope and ownership.
 */
#ifndef MULIB_OUTBOX_H
#define MULIB_OUTBOX_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,payload;int acked;} mulib_outbox_record;
int mulib_outbox_enqueue(mulib_outbox_record *r,size_t *n,size_t cap,uint64_t id,uint64_t payload);
int mulib_outbox_ack(mulib_outbox_record *r,size_t n,uint64_t id);
int mulib_outbox_next(const mulib_outbox_record *r,size_t n,size_t *index);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_OUTBOX) && !defined(MULIB_OUTBOX_IMPLEMENTED)
#define MULIB_OUTBOX_IMPLEMENTED
int mulib_outbox_enqueue(mulib_outbox_record *r,size_t *n,size_t cap,uint64_t id,uint64_t payload){
    if(!r||!n||*n>cap||!id)return 0;
    for(size_t i=0;i<*n;i++)if(r[i].id==id)return r[i].payload==payload?2:0;
    if(*n==cap)return 0;
    r[(*n)++]=(mulib_outbox_record){
    id,payload,0}
    ;
    return 1;
}
int mulib_outbox_ack(mulib_outbox_record *r,size_t n,uint64_t id){
    if(!r)return 0;
    for(size_t i=0;i<n;i++)if(r[i].id==id){
        r[i].acked=1;
        return 1;
    }
    return 0;
}
int mulib_outbox_next(const mulib_outbox_record *r,size_t n,size_t *index){
    if(!r||!index)return 0;
    for(size_t i=0;i<n;i++)if(!r[i].acked){
        *index=i;
        return 1;
    }
    return 0;
}
#endif
