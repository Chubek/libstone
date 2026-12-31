#include "mulib-ext2.h"
#include <assert.h>
int main(void) {
unsigned char p[1082]={0};memcpy(p+1080,"\x53\xef",2);assert(mulib_ext2(p,sizeof p));assert(!mulib_ext2(p,sizeof p-1));
return 0;
}
