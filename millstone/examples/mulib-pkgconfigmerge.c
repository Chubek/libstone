#include "mulib-pkgconfigmerge.h"
#include <assert.h>
int main(void) {
unsigned char a[32]={0},b[32]={1},c[32]={2};assert(mulib_pkgconfigmerge(a,a,b)==1);assert(mulib_pkgconfigmerge(a,b,a)==2);assert(mulib_pkgconfigmerge(a,b,c)==3);
return 0;
}
