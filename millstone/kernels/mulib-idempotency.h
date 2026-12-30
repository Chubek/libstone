/* Bounded request/result index using full caller-provided 32-byte payload fingerprints.
 * Define MULIB_IMPL_IDEMPOTENCY in exactly one C translation unit.
 * See manual/mulib-idempotency.md for scope and ownership.
 */
#ifndef MULIB_IDEMPOTENCY_H
#define MULIB_IDEMPOTENCY_H
#include <stddef.h>
#include <stdint.h>
#include <limits.h>
#include <string.h>
#include <math.h>

#ifdef __cplusplus
extern "C" {
#endif
typedef struct {uint64_t id,result;uint8_t fingerprint[32];} mulib_idempotency_entry;
int mulib_idempotency_record(mulib_idempotency_entry *e,size_t *n,size_t cap,uint64_t id,const uint8_t digest[32],uint64_t result,uint64_t *original);
#ifdef __cplusplus
}
#endif
#endif
#if defined(MULIB_IMPL_IDEMPOTENCY) && !defined(MULIB_IDEMPOTENCY_IMPLEMENTED)
#define MULIB_IDEMPOTENCY_IMPLEMENTED
int mulib_idempotency_record(mulib_idempotency_entry *e,size_t *n,size_t cap,uint64_t id,const uint8_t digest[32],uint64_t result,uint64_t *original){
    if(!e||!n||*n>cap||!id||!digest||!original)return 0;
    for(size_t i=0;i<*n;i++)if(e[i].id==id){
        if(memcmp(e[i].fingerprint,digest,32))return 0;
        *original=e[i].result;
        return 2;
    }
    if(*n==cap)return 0;
    e[*n].id=id;
    e[*n].result=result;
    memcpy(e[*n].fingerprint,digest,32);
    ++*n;
    *original=result;
    return 1;
}
#endif
