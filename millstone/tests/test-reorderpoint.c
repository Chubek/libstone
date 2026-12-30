#define MULIB_IMPL_REORDERPOINT
#include "mulib-reorderpoint.h"
#include <assert.h>
int main(void) {
double v;assert(mulib_reorderpoint_estimate(80,4,50,&v)&&v==370);
return 0;
}
