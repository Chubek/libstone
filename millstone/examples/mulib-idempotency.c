#define MULIB_IMPL_IDEMPOTENCY
#include "mulib-idempotency.h"
#include <assert.h>
int main(void) {
mulib_idempotency_entry e[1];size_t n=0;uint8_t d[32]={0};uint64_t r;assert(mulib_idempotency_record(e,&n,1,1,d,5,&r)==1);assert(mulib_idempotency_record(e,&n,1,1,d,7,&r)==2&&r==5);d[0]=1;assert(!mulib_idempotency_record(e,&n,1,1,d,7,&r));
return 0;
}
