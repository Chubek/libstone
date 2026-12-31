#include "mulib-repodiff.h"
#include <assert.h>
int main(void) {
unsigned char a[32]={0},b[32]={1};assert(mulib_repodiff(a,a));assert(!mulib_repodiff(a,b));
return 0;
}
