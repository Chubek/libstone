#include "mulib-fsmerge.h"
#include <assert.h>
int main(void) {
mulib_fstree_node a={0},b={0},o[2];a.path="a";b.path="b";a.mode=b.mode=0100644;size_t n;assert(mulib_fsmerge(&a,1,&b,1,o,2,&n)&&n==2);
return 0;
}
