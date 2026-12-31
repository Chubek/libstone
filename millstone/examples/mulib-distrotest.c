#include "mulib-distrotest.h"
#include <assert.h>
int main(void) {
const char *m[]={"init","login:"};size_t n;assert(mulib_distrotest("Linux init ... login:",m,2,&n)&&n==2);
return 0;
}
