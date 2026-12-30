#define MULIB_IMPL_ROUNDING
#include "mulib-rounding.h"
#include <assert.h>
int main(void) {
int64_t x; assert(mulib_rounding_div(19980,100,mulib_rounding_FLOOR,&x)&&x==199); assert(mulib_rounding_div(-5,2,mulib_rounding_HALF_EVEN,&x)&&x==-2); assert(mulib_rounding_div(-5,2,mulib_rounding_FLOOR,&x)&&x==-3); assert(!mulib_rounding_div(1,2,mulib_rounding_EXACT,&x));
return 0;
}
