#define MULIB_IMPL_SAFETYSTOCK
#include "mulib-safetystock.h"
#include <assert.h>
int main(void) {
double x;assert(mulib_safetystock_estimate(15,4,1.645,&x)&&fabs(x-49.35)<1e-8);
return 0;
}
