#define MULIB_IMPL_EOQ
#include "mulib-eoq.h"
#include <assert.h>
int main(void) {
double v;assert(mulib_eoq_estimate(100,50,1,&v)&&v==100);
return 0;
}
