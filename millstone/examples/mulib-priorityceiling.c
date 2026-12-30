#define MULIB_IMPL_PRIORITYCEILING
#include "mulib-priorityceiling.h"
#include <assert.h>
int main(void) {
uint32_t c[]={2,1};uint8_t h[]={1,0};assert(mulib_priorityceiling_effective(5,c,h,2)==2);
return 0;
}
