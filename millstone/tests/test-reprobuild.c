#include "mulib-reprobuild.h"
#include <assert.h>
int main(void) {
unsigned char a[32]={0},b[32]={1};assert(mulib_reprobuild(a,a));assert(!mulib_reprobuild(a,b));
return 0;
}
