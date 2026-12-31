#include "mulib-fspathsafe.h"
#include <assert.h>
int main(void) {
char b[40];assert(mulib_fspathsafe("/root","etc/a",b,sizeof b)&&!strcmp(b,"/root/etc/a"));assert(!mulib_fspathsafe("/root","../x",b,sizeof b));
return 0;
}
