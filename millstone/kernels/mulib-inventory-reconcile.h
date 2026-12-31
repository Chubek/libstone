/* Reconcile two keyed SKU/lot/location inventory snapshots. */
#ifndef MULIB_INVENTORY_RECONCILE_H
#define MULIB_INVENTORY_RECONCILE_H
#include "detail/mulib-intellimart-core.h"

typedef struct {uint64_t sku,lot,location,quantity;} mulib_inventory_reconcile_item;
typedef struct {uint64_t sku,lot,location;int64_t delta;} mulib_inventory_reconcile_change;
static inline int mulib_inventory_reconcile_key(mulib_inventory_reconcile_item a,mulib_inventory_reconcile_item b) {
    return a.sku==b.sku&&a.lot==b.lot&&a.location==b.location;
}
static inline int mulib_inventory_reconcile_valid(const mulib_inventory_reconcile_item *a,size_t n) {
    if(!a&&n)return 0;
    for(size_t i=0;i<n;i++){
        if(!a[i].sku||!a[i].lot||!a[i].location)return 0;
        for(size_t j=0;j<i;j++)if(mulib_inventory_reconcile_key(a[i],a[j]))return 0;
    }
    return 1;
}
static inline int mulib_inventory_reconcile_compare(const mulib_inventory_reconcile_item *a,size_t n,const mulib_inventory_reconcile_item *b,size_t m,mulib_inventory_reconcile_change *out,size_t cap,size_t *used) {
    if(!used||(!out&&cap)||!mulib_inventory_reconcile_valid(a,n)||!mulib_inventory_reconcile_valid(b,m))return 0;
    for(unsigned pass=0;pass<2;pass++){
        size_t k=0;
        for(size_t i=0;i<n;i++){
            size_t j=0;while(j<m&&!mulib_inventory_reconcile_key(a[i],b[j]))j++;
            int64_t d;if(!mulib_im_delta(a[i].quantity,j<m?b[j].quantity:0,&d))return 0;
            if(d){
                if(k==cap)return 0;
                if(pass){out[k].sku=a[i].sku;out[k].lot=a[i].lot;out[k].location=a[i].location;out[k].delta=d;}k++;
            }
        }
        for(size_t j=0;j<m;j++){
            size_t i=0;while(i<n&&!mulib_inventory_reconcile_key(a[i],b[j]))i++;
            if(i==n&&b[j].quantity){
                if(k==cap||b[j].quantity>INT64_MAX)return 0;
                if(pass){out[k].sku=b[j].sku;out[k].lot=b[j].lot;out[k].location=b[j].location;out[k].delta=(int64_t)b[j].quantity;}k++;
            }
        }
        if(pass)*used=k;
    }
    return 1;
}
#endif /* MULIB_INVENTORY_RECONCILE_H */
