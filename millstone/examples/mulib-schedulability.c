#define MULIB_IMPL_SCHEDULABILITY
#include "mulib-schedulability.h"
#include <assert.h>
int main(void) {
mulib_schedulability_task t[]={{1,5,5},{2,10,10}};uint64_t r[2];assert(mulib_schedulability_check(t,2,0,100,r)==1&&r[1]==3);
return 0;
}
