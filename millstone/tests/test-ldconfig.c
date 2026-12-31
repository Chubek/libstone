#include "mulib-ldconfig.h"
#include <assert.h>
int main(void) {
const char *n[]={"libc.so.6"},*p[]={"lib/libc.so.6"};uint8_t c[]={1};size_t k;assert(mulib_ldconfig("libc.so.6",n,p,c,1,&k));
return 0;
}
