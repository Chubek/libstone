#define MULIB_IMPL_SHIPMENTFILL
#include "mulib-shipmentfill.h"
#include <assert.h>
int main(void) {
uint32_t a[]={10,10},b[]={10,5};double i,o;assert(mulib_shipmentfill_rate(a,b,2,&i,&o)&&i==.75&&o==.5);
return 0;
}
