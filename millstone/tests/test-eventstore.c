#define MULIB_IMPL_EVENTSTORE
#include "mulib-eventstore.h"
#include <assert.h>
int main(void) {
mulib_eventstore_version v={1,0};assert(mulib_eventstore_advance(&v,0,2));assert(!mulib_eventstore_advance(&v,0,1));
return 0;
}
