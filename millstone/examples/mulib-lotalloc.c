#define MULIB_IMPL_LOTALLOC
#include "mulib-lotalloc.h"
#include <assert.h>
int main(void) {
mulib_lotalloc_lot l[]={{1,3},{2,6}};uint64_t o[2];assert(mulib_lotalloc_plan(l,2,5,o)&&o[0]==3&&o[1]==2);assert(!mulib_lotalloc_plan(l,2,10,o));
return 0;
}
