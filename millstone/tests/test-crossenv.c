#include "mulib-crossenv.h"
#include <assert.h>
int main(void) {
char b[64];assert(mulib_crossenv("/x y",b,sizeof b)&&!strcmp(b,"--sysroot=/x y"));
return 0;
}
