#include "mulib-diskimage.h"
#include <assert.h>
int main(void) {
unsigned char a[8]={0},b[]={2,3};assert(mulib_diskimage(a,8,4,b,2)&&a[5]==3);assert(!mulib_diskimage(a,8,7,b,2));
return 0;
}
