#define MULIB_IMPL_BASKET
#include "mulib-basket.h"
#include <assert.h>
int main(void) {
mulib_basket_line l[2];size_t n=0;assert(mulib_basket_add(l,&n,2,(mulib_basket_line){1,2,3}));assert(mulib_basket_add(l,&n,2,(mulib_basket_line){1,2,4})&&n==1&&l[0].qty==7);assert(mulib_basket_remove(l,&n,0,7)&&n==0);
return 0;
}
