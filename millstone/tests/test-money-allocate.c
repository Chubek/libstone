#define MULIB_IMPL_MONEY_ALLOCATE
#include "mulib-money-allocate.h"
#include <assert.h>
int main(void) {
uint32_t w[]={1,1,1},o[3];assert(mulib_money_allocate_split(100,w,3,o));assert(o[0]==34&&o[1]==33&&o[2]==33);
return 0;
}
