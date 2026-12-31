#include "mulib-fsxattr.h"
#include <assert.h>
int main(void) {
const char *a[]={"user.x","security.selinux"};size_t z[]={2,3};assert(mulib_fsxattr(a,z,2,5));assert(!mulib_fsxattr(a,z,2,4));
return 0;
}
