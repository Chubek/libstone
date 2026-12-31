#include "mulib-pacman-package.h"
#include <assert.h>
int main(void) {
const char s[]="pkgname = base\n";mulib_distro_view v;assert(mulib_pacman_package(s,sizeof s-1,"pkgname",&v)&&v.n==4);
return 0;
}
