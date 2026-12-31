#include "mulib-disklayout.h"
#include <assert.h>
int main(void) {
uint64_t a;assert(mulib_disklayout(1,8,4,20,&a)&&a==4);assert(!mulib_disklayout(19,8,4,20,&a));
return 0;
}
