#include "mulib-pkgsplit.h"
#include <assert.h>
int main(void) {
assert(mulib_pkgsplit("usr/include/x.h")==2);assert(mulib_pkgsplit("usr/bin/x")==1);
return 0;
}
