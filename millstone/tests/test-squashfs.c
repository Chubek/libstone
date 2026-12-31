#include "mulib-squashfs.h"
#include <assert.h>
int main(void) {
unsigned char p[4]={0};memcpy(p+0,"hsqs",4);assert(mulib_squashfs(p,sizeof p));assert(!mulib_squashfs(p,sizeof p-1));
return 0;
}
