#include "mulib-sysroot.h"
#include <assert.h>
int main(void) {
char b[40];assert(mulib_sysroot("/sysroot","/lib/libc.so",b,40)&&!strcmp(b,"/sysroot/lib/libc.so"));
return 0;
}
