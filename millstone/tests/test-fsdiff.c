#include "mulib-fsdiff.h"
#include <assert.h>
int main(void) {
mulib_fstree_node a={0},b={0};a.path=b.path="x";a.mode=b.mode=0100644;b.size=2;uint8_t c,d;assert(mulib_fsdiff(&a,1,&b,1,&c,&d)&&c&&!d);
return 0;
}
