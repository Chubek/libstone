/** @file mulib-exchange-events.h
 * @brief Allocation-free pull events over a validated exchange tape, including empty containers.
 */
#ifndef MULIB_EXCHANGE_EVENTS_H
#define MULIB_EXCHANGE_EVENTS_H
#include "mulib-exchange-value.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum mulib_ex_event_kind { MULIB_EX_BEGIN, MULIB_EX_SCALAR, MULIB_EX_END } mulib_ex_event_kind;
typedef struct mulib_ex_event {
    mulib_ex_event_kind kind; const mulib_ex_node *node; size_t index, depth;
} mulib_ex_event;
typedef struct mulib_ex_events {
    mulib_ex_view input; size_t pos,depth;
    struct { size_t index,left; } stack[MULIB_EX_MAX_DEPTH];
} mulib_ex_events;
static inline int mulib_ex_container_kind(mulib_ex_kind k)
{
    return k==MULIB_EX_ARRAY||k==MULIB_EX_MAP||k==MULIB_EX_RECORD||k==MULIB_EX_FIELD||
        k==MULIB_EX_TAG||k==MULIB_EX_ANCHOR||k==MULIB_EX_ELEMENT||k==MULIB_EX_ATTRIBUTE||
        k==MULIB_EX_TABLE||k==MULIB_EX_ROW;
}
static inline mulib_ex_status mulib_ex_events_init(mulib_ex_events *r,mulib_ex_view v,const mulib_ex_limits *l)
{
    mulib_ex_status st;
    if(!r)return MULIB_EX_INVALID;
    st=mulib_ex_validate(v,l,NULL);if(st)return st;
    r->input=v;r->pos=r->depth=0;return MULIB_EX_OK;
}
/* 1 event, 0 end, -1 invalid state. Tape must be immutable for the iterator lifetime. */
static inline int mulib_ex_events_next(mulib_ex_events *r,mulib_ex_event *e)
{
    size_t i;
    if(!r||!e||!r->input.nodes||r->pos>r->input.count||r->depth>MULIB_EX_MAX_DEPTH) return -1;
    if(r->depth && !r->stack[r->depth-1].left) {
        i=r->stack[r->depth-1].index;
        if(i>=r->input.count)return -1;
        --r->depth;e->kind=MULIB_EX_END;e->index=i;e->node=r->input.nodes+i;e->depth=r->depth;return 1;
    }
    if(r->pos==r->input.count) return r->depth?-1:0;
    i=r->pos;
    if(mulib_ex_container_kind(r->input.nodes[i].kind)&&r->depth==MULIB_EX_MAX_DEPTH)return -1;
    if(r->depth)--r->stack[r->depth-1].left;
    ++r->pos;e->index=i;e->node=r->input.nodes+i;e->depth=r->depth;
    if(mulib_ex_container_kind(e->node->kind)) {
        e->kind=MULIB_EX_BEGIN;r->stack[r->depth].index=i;r->stack[r->depth].left=e->node->children;++r->depth;
    } else e->kind=MULIB_EX_SCALAR;
    return 1;
}
#ifdef __cplusplus
}
#endif
#endif
