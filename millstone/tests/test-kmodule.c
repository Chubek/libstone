#include "mulib-kmodule.h"
#include <assert.h>
int main(void) {
mulib_distro_view v;assert(mulib_kmodule("kernel/virtio.ko.zst",&v)&&v.n==6);
return 0;
}
