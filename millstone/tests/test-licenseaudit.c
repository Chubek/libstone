#include "mulib-licenseaudit.h"
#include <assert.h>
int main(void) {
const char *a[]={"MIT","GPL-2.0-only"},*b[]={"MIT"};size_t k;assert(mulib_licenseaudit(a,2,b,1,&k)==2&&k==1);
return 0;
}
