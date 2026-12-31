#include "mulib-pkgrel.h"
#include <assert.h>
int main(void) {
mulib_distro_view n,o,v;assert(mulib_pkgrel("libc >= 1.2",11,&n,&o,&v)&&n.n==4&&o.n==2);
return 0;
}
