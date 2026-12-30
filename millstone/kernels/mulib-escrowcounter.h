/* Unique terminal grants with cumulative spending and explicit fenced closure.
 * Define MULIB_IMPL_ESCROWCOUNTER in exactly one C translation unit.
 * See manual/mulib-escrowcounter.md for scope and ownership.
 */
#ifndef MULIB_ESCROWCOUNTER_H
#define MULIB_ESCROWCOUNTER_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,limit,spent;int closed;} mulib_escrowcounter_grant;
typedef struct {uint64_t free_rights;mulib_escrowcounter_grant *grants;size_t n,cap;} mulib_escrowcounter_state;
int mulib_escrowcounter_issue(mulib_escrowcounter_state *s,uint64_t id,uint64_t amount);
int mulib_escrowcounter_observe(mulib_escrowcounter_state *s,uint64_t id,uint64_t cumulative);
int mulib_escrowcounter_close(mulib_escrowcounter_state *s,uint64_t id,uint64_t final_spent,int fenced);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_ESCROWCOUNTER) && !defined(MULIB_ESCROWCOUNTER_IMPLEMENTED)
#define MULIB_ESCROWCOUNTER_IMPLEMENTED
int mulib_escrowcounter_issue(mulib_escrowcounter_state *s,uint64_t id,uint64_t amount){
    if(!s||!s->grants||s->n>=s->cap||!id||!amount||amount>s->free_rights)return 0;
    for(size_t i=0;i<s->n;i++)if(s->grants[i].id==id)return 0;
    s->grants[s->n++]=(mulib_escrowcounter_grant){
    id,amount,0,0}
    ;
    s->free_rights-=amount;
    return 1;
}
int mulib_escrowcounter_observe(mulib_escrowcounter_state *s,uint64_t id,uint64_t cumulative){
    if(!s||!s->grants||s->n>s->cap)return 0;
    for(size_t i=0;i<s->n;i++){
        mulib_escrowcounter_grant *g=s->grants+i;
        if(g->id==id){
            if(cumulative<=g->spent)return 2;
            if(g->closed||cumulative>g->limit)return 0;
            g->spent=cumulative;
            return 1;
        }
    }
    return 0;
}
int mulib_escrowcounter_close(mulib_escrowcounter_state *s,uint64_t id,uint64_t final_spent,int fenced){
    if(!s||!s->grants||s->n>s->cap||!fenced)return 0;
    for(size_t i=0;i<s->n;i++){
        mulib_escrowcounter_grant *g=s->grants+i;
        if(g->id==id){
            if(g->closed)return g->spent==final_spent?2:0;
            if(final_spent<g->spent||final_spent>g->limit||g->limit-final_spent>UINT64_MAX-s->free_rights)return 0;
            g->spent=final_spent;
            g->closed=1;
            s->free_rights+=g->limit-final_spent;
            return 1;
        }
    }
    return 0;
}
#endif
