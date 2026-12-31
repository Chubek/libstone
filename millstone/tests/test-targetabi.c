#include "mulib-targetabi.h"
#include <assert.h>
int main(void) {
unsigned b,m;assert(mulib_targetabi("i686",&b,&m)&&b==32&&m==3);
return 0;
}
