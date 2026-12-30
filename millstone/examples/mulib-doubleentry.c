#define MULIB_IMPL_DOUBLEENTRY
#include "mulib-doubleentry.h"
#include <assert.h>
int main(void) {
mulib_doubleentry_entry a[]={{1,100,0},{2,0,100}};assert(mulib_doubleentry_balanced(a,2));a[1].credit=99;assert(!mulib_doubleentry_balanced(a,2));
return 0;
}
