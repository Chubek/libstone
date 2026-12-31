#include "mulib-rootdiscover.h"
#include <assert.h>
int main(void) {
const char *p[]={"/dev/x"},*u[]={"abc"},*l[]={"root"};size_t k;assert(mulib_rootdiscover("UUID=abc",p,u,l,1,&k));
return 0;
}
