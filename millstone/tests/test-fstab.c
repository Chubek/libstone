#include "mulib-fstab.h"
#include <assert.h>
int main(void) {
const char s[]="UUID=x / ext4 defaults 0 1";mulib_distro_view f[6];assert(mulib_fstab(s,sizeof s-1,f)&&f[2].n==4);
return 0;
}
