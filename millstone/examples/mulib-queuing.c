#define MULIB_IMPL_QUEUING
#include "mulib-queuing.h"
#include <assert.h>
int main(void) {
mulib_queuing_result r;assert(mulib_queuing_mm1(2,4,&r)&&r.utilization==.5&&r.queue==.25);assert(!mulib_queuing_mm1(4,4,&r));
return 0;
}
