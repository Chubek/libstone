#include "mulib-imagecompare.h"
#include <assert.h>
int main(void) {
unsigned char a[]={1,2},b[]={1,3};size_t k;assert(mulib_imagecompare(a,2,b,2,&k)==2&&k==1);
return 0;
}
