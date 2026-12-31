#include "mulib-cpio-fs.h"
#include <assert.h>
int main(void) {
const char *p[]={"bin/sh","bin","etc"};size_t o[3];assert(mulib_cpio_fs(p,3,o)&&o[0]==1);
return 0;
}
