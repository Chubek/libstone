#define MULIB_IMPL_INBOX
#include "mulib-inbox.h"
#include <assert.h>
int main(void) {
mulib_inbox_key k[2],x={1,1,1};size_t n=0;assert(mulib_inbox_accept(k,&n,2,x)==1);assert(mulib_inbox_accept(k,&n,2,x)==2&&n==1);
return 0;
}
