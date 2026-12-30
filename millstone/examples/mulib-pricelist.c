#define MULIB_IMPL_PRICELIST
#include "mulib-pricelist.h"
#include <assert.h>
int main(void) {
mulib_pricelist_price p[]={{1,1,0,10,5},{1,2,5,20,7}},o;assert(mulib_pricelist_lookup(p,2,1,5,&o)&&o.minor==7);assert(!mulib_pricelist_lookup(p,2,1,20,&o));
return 0;
}
