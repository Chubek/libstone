#define MULIB_IMPL_SHRINKAGE
#include "mulib-shrinkage.h"
#include <assert.h>
int main(void) {
uint64_t m;double r;assert(mulib_shrinkage_measure(100,95,&m,&r)&&m==5&&fabs(r-.05)<1e-9);
return 0;
}
