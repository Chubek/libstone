#include "mulib-buildenv.h"
#include <assert.h>
int main(void) {
const char *e[]={"PATH=/bin","CC=cc"};assert(mulib_buildenv(e,2));e[1]="PATH=/tmp";assert(!mulib_buildenv(e,2));
return 0;
}
