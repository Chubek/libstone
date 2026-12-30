#define MULIB_IMPL_CASHROUND
#include "mulib-cashround.h"
#include <assert.h>
int main(void) {
uint32_t v;assert(mulib_cashround_nearest(103,5,&v)&&v==105);assert(mulib_cashround_nearest(102,5,&v)&&v==100);
return 0;
}
