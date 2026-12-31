#include "mulib-pkgtest.h"
#include <assert.h>
int main(void) {
int a[]={0,1},b[]={0,2};size_t i;assert(mulib_pkgtest(a,b,2,&i)==2&&i==1);
return 0;
}
