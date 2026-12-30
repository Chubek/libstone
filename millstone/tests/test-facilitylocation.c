#define MULIB_IMPL_FACILITYLOCATION
#include "mulib-facilitylocation.h"
#include <assert.h>
int main(void) {
uint32_t d[]={1,6,3,2},w[]={2,3};uint64_t o[]={0,0},t;size_t k;assert(mulib_facilitylocation_choose(d,w,o,2,2,&k,&t)&&k==1&&t==12);
return 0;
}
