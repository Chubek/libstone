#define MULIB_IMPL_VARIABLE_BARCODE
#include "mulib-variable-barcode.h"
#include <assert.h>
int main(void) {
mulib_variable_barcode_result r;assert(mulib_variable_barcode_parse("00000000",8,"00",2,2,3,&r)&&r.item==0&&r.measure==0);assert(!mulib_variable_barcode_parse("00000001",8,"00",2,2,3,&r));
return 0;
}
