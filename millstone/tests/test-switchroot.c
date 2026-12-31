#include "mulib-switchroot.h"
#include <assert.h>
int main(void) {
const char *a[4];assert(mulib_switchroot("/newroot","/sbin/init",a,4)&&!strcmp(a[0],"switch_root"));
return 0;
}
