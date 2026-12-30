#define MULIB_IMPL_DISCOUNT
#include "mulib-discount.h"
#include <assert.h>
int main(void) {
uint32_t d,n;assert(mulib_discount_apply(999,2000,500,&d,&n)&&d==199&&n==800);
return 0;
}
