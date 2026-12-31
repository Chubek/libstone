#include "mulib-pkgcnf.h"
#include <assert.h>
int main(void) {
size_t p[]={1,2},n;int o[3];assert(mulib_pkgcnf(0,p,2,o,3,&n)&&o[0]==-1&&o[2]==3);
return 0;
}
