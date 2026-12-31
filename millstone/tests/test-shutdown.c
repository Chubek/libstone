#include "mulib-shutdown.h"
#include <assert.h>
int main(void) {
size_t s[]={0,2,1},o[3];assert(mulib_shutdown(s,3,o)&&o[0]==1);
return 0;
}
