#include "mulib-sysusers.h"
#include <assert.h>
int main(void) {
uint32_t u[]={100,101},x;assert(mulib_sysusers(u,2,100,110,&x)&&x==102);
return 0;
}
