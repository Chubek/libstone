#define MULIB_IMPL_PRODUCT_CODE
#include "mulib-product-code.h"
#include <assert.h>
int main(void) {
assert(mulib_product_code_classify("4006381333931",13)==mulib_product_code_GTIN);assert(mulib_product_code_classify("A-1",3)==mulib_product_code_LOCAL);assert(mulib_product_code_classify("4006381333932",13)==mulib_product_code_INVALID);
return 0;
}
