#include "mulib-loopplan.h"
#include <assert.h>
int main(void) {
uint64_t a;assert(mulib_loopplan(1,8,4,20,&a)&&a==4);assert(!mulib_loopplan(19,8,4,20,&a));
return 0;
}
