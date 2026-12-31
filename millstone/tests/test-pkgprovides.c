#include "mulib-pkgprovides.h"
#include <assert.h>
int main(void) {
const char *p[]={"libc","libc","x"};size_t o[]={2,3,4},r[2],n;assert(mulib_pkgprovides("libc",p,o,3,r,2,&n)&&n==2&&r[1]==3);
return 0;
}
