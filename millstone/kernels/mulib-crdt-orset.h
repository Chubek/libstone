/* Observed-remove set with unique add tags and retained tombstones.
 * Define MULIB_IMPL_CRDT_ORSET in exactly one C translation unit.
 * See manual/mulib-crdt-orset.md for scope and ownership.
 */
#ifndef MULIB_CRDT_ORSET_H
#define MULIB_CRDT_ORSET_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t value,tag;int removed;} mulib_crdt_orset_entry;
int mulib_crdt_orset_merge_entry(mulib_crdt_orset_entry *e,size_t *n,size_t cap,mulib_crdt_orset_entry x);
void mulib_crdt_orset_remove(mulib_crdt_orset_entry *e,size_t n,uint64_t value);
int mulib_crdt_orset_contains(const mulib_crdt_orset_entry *e,size_t n,uint64_t value);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_CRDT_ORSET) && !defined(MULIB_CRDT_ORSET_IMPLEMENTED)
#define MULIB_CRDT_ORSET_IMPLEMENTED
int mulib_crdt_orset_merge_entry(mulib_crdt_orset_entry *e,size_t *n,size_t cap,mulib_crdt_orset_entry x){
    if(!e||!n||*n>cap||!x.tag)return 0;
    for(size_t i=0;i<*n;i++)if(e[i].tag==x.tag){
        if(e[i].value!=x.value)return 0;
        e[i].removed|=!!x.removed;
        return 1;
    }
    if(*n==cap)return 0;
    x.removed=!!x.removed;
    e[(*n)++]=x;
    return 1;
}
void mulib_crdt_orset_remove(mulib_crdt_orset_entry *e,size_t n,uint64_t value){
    for(size_t i=0;i<n;i++)if(e[i].value==value)e[i].removed=1;
}
int mulib_crdt_orset_contains(const mulib_crdt_orset_entry *e,size_t n,uint64_t value){
    for(size_t i=0;i<n;i++)if(e[i].value==value&&!e[i].removed)return 1;
    return 0;
}
#endif
