#define MULIB_IMPL_DECIMAL
#include "mulib-decimal.h"
#include <assert.h>
int main(void) {
mulib_decimal_value a={123,2},b={2,0},v;assert(mulib_decimal_mul(a,b,&v)&&v.coefficient==246&&v.scale==2);assert(!mulib_decimal_add(a,b,&v));assert(!mulib_decimal_mul((mulib_decimal_value){INT64_MIN,0},(mulib_decimal_value){-1,0},&v));
return 0;
}
