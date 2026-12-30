#define MULIB_IMPL_GAPTRACKER
#include "mulib-gaptracker.h"
#include <assert.h>
int main(void) {
mulib_gaptracker_state s={10,0};assert(mulib_gaptracker_observe(&s,12)==1&&s.contiguous==10);assert(mulib_gaptracker_observe(&s,11)==1&&s.contiguous==12);assert(mulib_gaptracker_observe(&s,12)==2);
return 0;
}
