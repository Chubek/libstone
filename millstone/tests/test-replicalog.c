#define MULIB_IMPL_REPLICALOG
#include "mulib-replicalog.h"
#include <assert.h>
int main(void) {
uint64_t s[]={3,4,5};size_t i;assert(mulib_replicalog_suffix(s,3,3,&i)&&i==1);assert(!mulib_replicalog_suffix(s,3,1,&i));
return 0;
}
