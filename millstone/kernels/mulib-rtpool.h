/* Caller-owned fixed-block pool using a free-index stack and live flags.
 * Define MULIB_IMPL_RTPOOL in exactly one C translation unit.
 * See manual/mulib-rtpool.md for scope and ownership.
 */
#ifndef MULIB_RTPOOL_H
#define MULIB_RTPOOL_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {size_t *free_indices;uint8_t *used;size_t capacity,free_count;} mulib_rtpool_state;
int mulib_rtpool_init(mulib_rtpool_state *s,size_t *indices,uint8_t *used,size_t cap);
int mulib_rtpool_take(mulib_rtpool_state *s,size_t *index);
int mulib_rtpool_release(mulib_rtpool_state *s,size_t i);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RTPOOL) && !defined(MULIB_RTPOOL_IMPLEMENTED)
#define MULIB_RTPOOL_IMPLEMENTED
int mulib_rtpool_init(mulib_rtpool_state *s,size_t *indices,uint8_t *used,size_t cap){
    if(!s||!indices||!used||!cap)return 0;
    for(size_t i=0;i<cap;i++){
        indices[i]=cap-1-i;
        used[i]=0;
    }
    *s=(mulib_rtpool_state){
    indices,used,cap,cap}
    ;
    return 1;
}
int mulib_rtpool_take(mulib_rtpool_state *s,size_t *index){
    if(!s||!s->free_indices||!s->used||!index||!s->free_count||s->free_count>s->capacity)return 0;
    size_t i=s->free_indices[s->free_count-1];
    if(i>=s->capacity||s->used[i])return 0;
    s->free_count--;
    s->used[i]=1;
    *index=i;
    return 1;
}
int mulib_rtpool_release(mulib_rtpool_state *s,size_t i){
    if(!s||!s->free_indices||!s->used||i>=s->capacity||!s->used[i]||s->free_count>=s->capacity)return 0;
    s->used[i]=0;
    s->free_indices[s->free_count++]=i;
    return 1;
}
#endif
