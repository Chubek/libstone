#define MULIB_IMPL_STOCKCOUNT
#include "mulib-stockcount.h"
#include <assert.h>
int main(void) {
int64_t v;assert(mulib_stockcount_delta(76,72,&v)&&v==-4);assert(!mulib_stockcount_delta(UINT64_MAX,0,&v));
return 0;
}
