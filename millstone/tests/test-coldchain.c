#define MULIB_IMPL_COLDCHAIN
#include "mulib-coldchain.h"
#include <assert.h>
int main(void) {
mulib_coldchain_state s={0,0,0,0};assert(mulib_coldchain_sample(&s,10,9,0,5));assert(mulib_coldchain_sample(&s,20,4,0,5)&&s.excursion==10);
return 0;
}
