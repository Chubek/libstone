#define MULIB_IMPL_REFUND
#include "mulib-refund.h"
#include <assert.h>
int main(void) {
mulib_refund_line l={100,3,0};uint32_t x;assert(mulib_refund_take(&l,1,&x)&&x==33);assert(mulib_refund_take(&l,2,&x)&&x==67);assert(!mulib_refund_take(&l,1,&x));
return 0;
}
