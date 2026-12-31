#include "mulib-socketactivation.h"
#include <assert.h>
int main(void) {
int f[2];assert(mulib_socketactivation(10,10,2,2,f)&&f[1]==4);
return 0;
}
