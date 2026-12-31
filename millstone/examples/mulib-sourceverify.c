#include "mulib-sourceverify.h"
#include <assert.h>
int main(void) {
unsigned char a[32]={0},b[32]={1};assert(mulib_sourceverify(a,a));assert(!mulib_sourceverify(a,b));
return 0;
}
