#include "mulib-kconfig.h"
#include <assert.h>
int main(void) {
int v;const char s[]="# CONFIG_X is not set\nCONFIG_Y=m\n";assert(mulib_kconfig(s,sizeof s-1,"CONFIG_X",&v)&&v==0);assert(mulib_kconfig(s,sizeof s-1,"CONFIG_Y",&v)&&v==1);
return 0;
}
