#define MULIB_IMPL_GTIN
#include "mulib-gtin.h"
#include <assert.h>
int main(void) {
assert(mulib_gtin_valid("4006381333931",13));assert(!mulib_gtin_valid("x",1));
return 0;
}
