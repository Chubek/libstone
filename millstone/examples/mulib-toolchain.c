#include "mulib-toolchain.h"
#include <assert.h>
int main(void) {
char s[64];assert(mulib_toolchain("i686-linux-musl-","gcc",s,64)&&!strcmp(s,"i686-linux-musl-gcc"));
return 0;
}
