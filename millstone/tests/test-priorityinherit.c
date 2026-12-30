#define MULIB_IMPL_PRIORITYINHERIT
#include "mulib-priorityinherit.h"
#include <assert.h>
int main(void) {
uint32_t b[]={1,5,9},e[3];size_t w[]={1,2,SIZE_MAX};assert(mulib_priorityinherit_compute(b,w,3,e)&&e[2]==1);
return 0;
}
