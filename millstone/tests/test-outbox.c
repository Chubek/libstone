#define MULIB_IMPL_OUTBOX
#include "mulib-outbox.h"
#include <assert.h>
int main(void) {
mulib_outbox_record r[2];size_t n=0,i;assert(mulib_outbox_enqueue(r,&n,2,1,99)==1);assert(mulib_outbox_next(r,n,&i)&&i==0);assert(mulib_outbox_ack(r,n,1)&&!mulib_outbox_next(r,n,&i));
return 0;
}
