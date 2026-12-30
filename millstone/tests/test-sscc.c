#define MULIB_IMPL_SSCC
#include "mulib-sscc.h"
#include <assert.h>
int main(void) {
assert(mulib_sscc_valid("000000000000000000",18));assert(!mulib_sscc_valid("x",1));
return 0;
}
