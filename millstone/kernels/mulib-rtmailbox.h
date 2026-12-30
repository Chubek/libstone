/* Bounded single-context FIFO of fixed-width messages.
 * Define MULIB_IMPL_RTMAILBOX in exactly one C translation unit.
 * See manual/mulib-rtmailbox.md for scope and ownership.
 */
#ifndef MULIB_RTMAILBOX_H
#define MULIB_RTMAILBOX_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t *items;size_t capacity,head,count;} mulib_rtmailbox_state;
int mulib_rtmailbox_push(mulib_rtmailbox_state *s,uint64_t msg);
int mulib_rtmailbox_pop(mulib_rtmailbox_state *s,uint64_t *msg);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_RTMAILBOX) && !defined(MULIB_RTMAILBOX_IMPLEMENTED)
#define MULIB_RTMAILBOX_IMPLEMENTED
int mulib_rtmailbox_push(mulib_rtmailbox_state *s,uint64_t msg){
    if(!s||!s->items||!s->capacity||s->head>=s->capacity||s->count>=s->capacity)return 0;
    size_t i=s->count>=s->capacity-s->head?s->count-(s->capacity-s->head):s->head+s->count;
    s->items[i]=msg;
    s->count++;
    return 1;
}
int mulib_rtmailbox_pop(mulib_rtmailbox_state *s,uint64_t *msg){
    if(!s||!s->items||!msg||!s->count||s->count>s->capacity||s->head>=s->capacity)return 0;
    *msg=s->items[s->head];
    if(++s->head==s->capacity)s->head=0;
    s->count--;
    return 1;
}
#endif
