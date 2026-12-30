#define MULIB_IMPL_BUNDLEPRICE
#include "mulib-bundleprice.h"
#include <assert.h>
int main(void) {
uint64_t v;assert(mulib_bundleprice_total(7,3,200,100,&v)&&v==500);
return 0;
}
