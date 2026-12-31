#include "mulib-erofs.h"
#include <assert.h>
int main(void) {
unsigned char p[1028]={0};memcpy(p+1024,"\xe2\xe1\xf5\xe0",4);assert(mulib_erofs(p,sizeof p));assert(!mulib_erofs(p,sizeof p-1));
return 0;
}
