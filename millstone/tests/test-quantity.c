#define MULIB_IMPL_QUANTITY
#include "mulib-quantity.h"
#include <assert.h>
int main(void) {
mulib_quantity_value o;assert(mulib_quantity_add((mulib_quantity_value){3,1},(mulib_quantity_value){4,1},&o)&&o.count==7);assert(!mulib_quantity_add((mulib_quantity_value){3,1},(mulib_quantity_value){4,2},&o));
return 0;
}
