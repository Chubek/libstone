#include "mulib-rootfscheck.h"
#include <assert.h>
int main(void) {
mulib_fstree_node n={0};n.path="init";n.mode=0100755;const char *p[]={"init"};assert(mulib_rootfscheck(&n,1,p,1));
return 0;
}
