#include "mulib-fsmanifest.h"
#include <assert.h>
int main(void) {
mulib_fstree_node a={0};a.path="init";a.mode=0100755;a.size=21;uint64_t z;assert(mulib_fsmanifest(&a,1,&z)&&z==21);
return 0;
}
