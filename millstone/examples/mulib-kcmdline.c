#include "mulib-kcmdline.h"
#include <assert.h>
int main(void) {
mulib_distro_view v;assert(mulib_kcmdline("quiet root=UUID=x","root",&v)&&v.n==6);
return 0;
}
