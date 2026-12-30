#define MULIB_IMPL_STOCKBALANCE
#include "mulib-stockbalance.h"
#include <assert.h>
int main(void) {
uint64_t o;assert(mulib_stockbalance_available(76,12,8,&o)&&o==56);assert(!mulib_stockbalance_available(1,2,0,&o));
return 0;
}
