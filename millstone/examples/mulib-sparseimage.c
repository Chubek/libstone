#include "mulib-sparseimage.h"
#include <assert.h>
int main(void) {
unsigned char p[]={0,0,1,0};uint8_t a[2];size_t n;assert(mulib_sparseimage(p,4,2,a,2,&n)&&!a[0]&&a[1]);
return 0;
}
