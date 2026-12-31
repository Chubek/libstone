#include "mulib-cpio-extract.h"
#include <assert.h>
int main(void) {
const char *p[]={"link","link/file"};uint8_t s[]={1,0};assert(!mulib_cpio_extract(p,s,2));s[0]=0;assert(mulib_cpio_extract(p,s,2));
return 0;
}
