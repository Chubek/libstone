#define MULIB_IMPL_FAULTINJECT
#include "mulib-faultinject.h"
#include <assert.h>
int main(void) {
mulib_faultinject_fault f[]={{1,5,1},{3,6,2}};uint64_t m;assert(mulib_faultinject_active(f,2,4,&m)&&m==3);
return 0;
}
