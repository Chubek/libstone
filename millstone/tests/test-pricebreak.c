#define MULIB_IMPL_PRICEBREAK
#include "mulib-pricebreak.h"
#include <assert.h>
int main(void) {
mulib_pricebreak_tier t[]={{1,10},{5,8}};uint64_t v;assert(mulib_pricebreak_total(t,2,6,&v)&&v==48);
return 0;
}
