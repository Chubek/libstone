/* Portable checksummed retail write-ahead log record framing and ordered replay. */
#ifndef MULIB_RETAIL_WAL_H
#define MULIB_RETAIL_WAL_H
#include "detail/mulib-intellimart-core.h"

#define MULIB_RETAIL_WAL_OVERHEAD 24u
typedef struct {uint64_t seq;uint32_t kind;const uint8_t *payload;size_t length;} mulib_retail_wal_record;
typedef int (*mulib_retail_wal_apply)(void *,const mulib_retail_wal_record *);
typedef int (*mulib_retail_wal_persist)(void *,const uint8_t *,size_t);
static inline int mulib_retail_wal_encode(mulib_retail_wal_record r,uint8_t *out,size_t cap,size_t *used) {
    if(!out||!used||!r.seq||!r.kind||(!r.payload&&r.length)||r.length>UINT32_MAX||cap<MULIB_RETAIL_WAL_OVERHEAD||r.length>cap-MULIB_RETAIL_WAL_OVERHEAD)return 0;
    if(r.length)memmove(out+20,r.payload,r.length);
    memcpy(out,"IMW1",4);mulib_im_put(out+4,r.seq,8);mulib_im_put(out+12,r.kind,4);mulib_im_put(out+16,r.length,4);
    mulib_im_put(out+20+r.length,mulib_im_crc(out,20+r.length),4);*used=24+r.length;return 1;
}
/* 1 complete; 2 truncated; 0 corrupt/invalid. */
static inline int mulib_retail_wal_decode(const uint8_t *p,size_t n,mulib_retail_wal_record *out,size_t *used) {
    if(!p||!out||!used)return 0;
    if(n<20)return 2;
    if(memcmp(p,"IMW1",4))return 0;
    uint64_t seq=mulib_im_get(p+4,8);uint32_t kind=(uint32_t)mulib_im_get(p+12,4),len=(uint32_t)mulib_im_get(p+16,4);
    if(!seq||!kind)return 0;
    if(n<24||len>n-24)return 2;
    if(mulib_im_get(p+20+len,4)!=mulib_im_crc(p,20+len))return 0;
    out->seq=seq;out->kind=kind;out->length=len;out->payload=p+20;*used=24+(size_t)len;return 1;
}
static inline int mulib_retail_wal_append(uint64_t *last,mulib_retail_wal_record r,uint8_t *scratch,size_t cap,mulib_retail_wal_persist persist,void *ctx) {
    size_t n;
    if(!last||*last==UINT64_MAX||r.seq!=*last+1||!persist||!mulib_retail_wal_encode(r,scratch,cap,&n)||!persist(ctx,scratch,n))return 0;
    *last=r.seq;return 1;
}
static inline int mulib_retail_wal_replay(const uint8_t *p,size_t n,uint64_t *last,size_t *consumed,mulib_retail_wal_apply apply,void *ctx) {
    if((!p&&n)||!last||!consumed||!apply)return 0;
    *consumed=0;
    while(*consumed<n){
        mulib_retail_wal_record r;size_t z;
        int status=mulib_retail_wal_decode(p+*consumed,n-*consumed,&r,&z);
        if(status!=1)return status;
        if(*last==UINT64_MAX||r.seq!=*last+1||!apply(ctx,&r))return 0;
        *last=r.seq;*consumed+=z;
    }
    return 1;
}
#endif /* MULIB_RETAIL_WAL_H */
