#include "mulib-initramfs-spec.h"
#include <assert.h>
int main(void) {
mulib_fstree_node n={0};n.path="init";n.mode=0100755;n.size=20;assert(mulib_initramfs_spec(&n,1));
return 0;
}
