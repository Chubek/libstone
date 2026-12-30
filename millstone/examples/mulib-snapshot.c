#define MULIB_IMPL_SNAPSHOT
#include "mulib-snapshot.h"
#include <assert.h>
int main(void) {
mulib_snapshot_header h;const uint8_t s[]={1,2,3};assert(mulib_snapshot_make(5,s,3,&h)&&mulib_snapshot_valid(h,s,3));assert(!mulib_snapshot_valid(h,s,2));
return 0;
}
