#define MULIB_IMPL_VRPTW
#include "mulib-vrptw.h"
#include <assert.h>
int main(void) {
mulib_vrptw_stop s[]={{10,20,2,3},{0,20,1,4}};uint64_t a[2],f;assert(mulib_vrptw_schedule(s,2,0,a,&f)&&a[0]==10&&a[1]==16&&f==17);
return 0;
}
