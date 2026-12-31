#include "mulib-fsnormalize.h"
#include <assert.h>
int main(void) {
mulib_fstree_node a={0};a.path="x";a.mode=0100644;assert(mulib_fsnormalize(&a,1,0,0,42)&&a.mtime==42);
return 0;
}
