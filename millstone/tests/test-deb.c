#include "mulib-deb.h"
#include <assert.h>
int main(void) {
mulib_distro_view a,b;assert(!mulib_deb((const unsigned char*)"!<arch>\n",8,&a,&b));
return 0;
}
