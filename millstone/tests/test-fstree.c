#include "mulib-fstree.h"
#include <assert.h>
int main(void) {
mulib_fstree_node a[2]={{0}};a[0].path="bin";a[0].mode=0040755;a[1].path="bin/sh";a[1].mode=0100755;assert(mulib_fstree_valid(a,2));a[0].mode=0120777;a[0].target="tmp";assert(!mulib_fstree_valid(a,2));
return 0;
}
