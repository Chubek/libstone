/* Record unique origin/generation/sequence triples in bounded caller memory.
 * Define MULIB_IMPL_INBOX in exactly one C translation unit.
 * See manual/mulib-inbox.md for scope and ownership.
 */
#ifndef MULIB_INBOX_H
#define MULIB_INBOX_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t origin,generation,seq;} mulib_inbox_key;
int mulib_inbox_accept(mulib_inbox_key *keys,size_t *n,size_t cap,mulib_inbox_key k);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_INBOX) && !defined(MULIB_INBOX_IMPLEMENTED)
#define MULIB_INBOX_IMPLEMENTED
int mulib_inbox_accept(mulib_inbox_key *keys,size_t *n,size_t cap,mulib_inbox_key k){
    if(!keys||!n||*n>cap||!k.origin||!k.generation||!k.seq)return 0;
    for(size_t i=0;i<*n;i++)if(keys[i].origin==k.origin&&keys[i].generation==k.generation&&keys[i].seq==k.seq)return 2;
    if(*n==cap)return 0;
    keys[(*n)++]=k;
    return 1;
}
#endif
