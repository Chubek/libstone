#define MULIB_IMPL_STOCKTRANSFER
#include "mulib-stocktransfer.h"
#include <assert.h>
int main(void) {
mulib_stocktransfer_state s={20,0,0};uint64_t v;assert(mulib_stocktransfer_record(&s,18,0)&&mulib_stocktransfer_remaining(&s,&v)&&v==2);assert(!mulib_stocktransfer_record(&s,3,1));assert(mulib_stocktransfer_record(&s,2,1));
return 0;
}
