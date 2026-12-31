/* Non-overlapping loading-dock reservations and earliest-gap search. */
#ifndef MULIB_DOCKBOOKING_H
#define MULIB_DOCKBOOKING_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t id,dock,start,end;unsigned cancelled;} mulib_dockbooking_entry;
typedef struct {mulib_dockbooking_entry *entries;size_t count,capacity;} mulib_dockbooking_book;
static inline int mulib_dockbooking_valid(const mulib_dockbooking_book *b) {
    if(!b||!b->entries||b->count>b->capacity)return 0;
    for(size_t i=0;i<b->count;i++){
        const mulib_dockbooking_entry *e=b->entries+i;
        if(!e->id||!e->dock||e->start>=e->end||e->cancelled>1)return 0;
        for(size_t j=0;j<i;j++){
            const mulib_dockbooking_entry *a=b->entries+j;
            if(a->id==e->id||(!a->cancelled&&!e->cancelled&&a->dock==e->dock&&a->start<e->end&&e->start<a->end))return 0;
        }
    }
    return 1;
}
static inline int mulib_dockbooking_reserve(mulib_dockbooking_book *b,uint64_t id,uint64_t dock,uint64_t start,uint64_t end) {
    if(!mulib_dockbooking_valid(b)||!id||!dock||start>=end)return 0;
    for(size_t i=0;i<b->count;i++){
        const mulib_dockbooking_entry *e=b->entries+i;
        if(e->id==id)return e->dock==dock&&e->start==start&&e->end==end?2:0;
    }
    for(size_t i=0;i<b->count;i++){
        const mulib_dockbooking_entry *e=b->entries+i;
        if(!e->cancelled&&e->dock==dock&&e->start<end&&start<e->end)return 0;
    }
    if(b->count==b->capacity)return 0;
    mulib_dockbooking_entry *e=b->entries+b->count++;e->id=id;e->dock=dock;e->start=start;e->end=end;e->cancelled=0;return 1;
}
static inline int mulib_dockbooking_cancel(mulib_dockbooking_book *b,uint64_t id) {
    if(!mulib_dockbooking_valid(b))return 0;
    for(size_t i=0;i<b->count;i++)if(b->entries[i].id==id){if(b->entries[i].cancelled)return 2;b->entries[i].cancelled=1;return 1;}
    return 0;
}
static inline int mulib_dockbooking_earliest(const mulib_dockbooking_book *b,uint64_t dock,uint64_t start,uint64_t duration,uint64_t until,uint64_t *out) {
    if(!out||!dock||!duration||!mulib_dockbooking_valid(b))return 0;
    for(;;){
        if(start>until||duration>until-start)return 0;
        uint64_t next=start;
        for(size_t i=0;i<b->count;i++){
            const mulib_dockbooking_entry *e=b->entries+i;
            if(!e->cancelled&&e->dock==dock&&e->start<start+duration&&start<e->end&&e->end>next)next=e->end;
        }
        if(next==start){*out=start;return 1;}start=next;
    }
}
#endif /* MULIB_DOCKBOOKING_H */
