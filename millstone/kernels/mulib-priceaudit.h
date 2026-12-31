/* Audit versioned shelf/POS prices against authoritative expected prices. */
#ifndef MULIB_PRICEAUDIT_H
#define MULIB_PRICEAUDIT_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t sku,version,minor;} mulib_priceaudit_price;
typedef enum {MULIB_PRICEAUDIT_OK,MULIB_PRICEAUDIT_STALE,MULIB_PRICEAUDIT_FUTURE,MULIB_PRICEAUDIT_MISMATCH,MULIB_PRICEAUDIT_UNKNOWN,MULIB_PRICEAUDIT_MISSING} mulib_priceaudit_status;
typedef struct {uint64_t sku;mulib_priceaudit_status status;int64_t delta;} mulib_priceaudit_issue;
static inline int mulib_priceaudit_compare(const mulib_priceaudit_price *expected,size_t n,const mulib_priceaudit_price *actual,size_t m,mulib_priceaudit_issue *out,size_t cap,size_t *used) {
    if((!expected&&n)||(!actual&&m)||(!out&&cap)||!used)return 0;
    for(unsigned side=0;side<2;side++){
        const mulib_priceaudit_price *p=side?actual:expected;size_t z=side?m:n;
        for(size_t i=0;i<z;i++){if(!p[i].sku||!p[i].version)return 0;for(size_t j=0;j<i;j++)if(p[i].sku==p[j].sku)return 0;}
    }
    for(unsigned pass=0;pass<2;pass++){
        size_t k=0;
        for(size_t i=0;i<m;i++){
            size_t j=0;while(j<n&&actual[i].sku!=expected[j].sku)j++;
            mulib_priceaudit_status s=MULIB_PRICEAUDIT_UNKNOWN;int64_t d=0;
            if(j<n){
                if(!mulib_im_delta(expected[j].minor,actual[i].minor,&d))return 0;
                s=actual[i].version<expected[j].version?MULIB_PRICEAUDIT_STALE:actual[i].version>expected[j].version?MULIB_PRICEAUDIT_FUTURE:d?MULIB_PRICEAUDIT_MISMATCH:MULIB_PRICEAUDIT_OK;
            }
            if(s!=MULIB_PRICEAUDIT_OK){if(k==cap)return 0;if(pass){out[k].sku=actual[i].sku;out[k].status=s;out[k].delta=d;}k++;}
        }
        for(size_t j=0;j<n;j++){
            size_t i=0;while(i<m&&actual[i].sku!=expected[j].sku)i++;
            if(i==m){if(k==cap)return 0;if(pass){out[k].sku=expected[j].sku;out[k].status=MULIB_PRICEAUDIT_MISSING;out[k].delta=0;}k++;}
        }
        if(pass)*used=k;
    }
    return 1;
}
#endif /* MULIB_PRICEAUDIT_H */
