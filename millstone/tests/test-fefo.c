#define MULIB_IMPL_FEFO
#include "mulib-fefo.h"
#include <assert.h>
int main(void) {
mulib_fefo_lot l[]={{2,1,10},{1,1,10},{3,5,4}};size_t i;assert(mulib_fefo_select(l,3,5,&i)&&i==1);
return 0;
}
