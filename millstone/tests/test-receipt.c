#define MULIB_IMPL_RECEIPT
#include "mulib-receipt.h"
#include <assert.h>
int main(void) {
mulib_receipt_line l[]={{999,199,80},{100,0,10}};mulib_receipt_totals o;assert(mulib_receipt_sum(l,2,&o)&&o.total==990);
return 0;
}
